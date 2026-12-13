#!/usr/bin/env python3
"""Experimental HGSS host/walker exchange using disposable copies and local files.

Never write an input save. Only the activation, result, and receipt cross
the host/walker boundary. Keep the private journal and original backups.
"""
import argparse
from datetime import datetime
import json
from pathlib import Path
import subprocess

from save_handler.source import (CopySaveSource, authenticate, canonical, durable_file,
    hexadecimal, read_bytes, sha, verified)
from save_handler.transfer import WalkTransfer, RESULT_FIELDS
from save_handler.enhancements import available, policy, load_preferences, save_preferences

PACKAGE_LIMIT=256*1024


def load_json(path):
    def unique(pairs):
        obj={}
        for k,v in pairs:
            if k in obj: raise ValueError("duplicate package key")
            obj[k]=v
        return obj
    return json.loads(read_bytes(path,PACKAGE_LIMIT),object_pairs_hook=unique)


def publish(path, obj):
    path=Path(path)
    data=canonical(obj)+b"\n"
    if len(data)>PACKAGE_LIMIT: raise ValueError("package exceeds size limit")
    if path.is_symlink(): raise ValueError("package destination is a symlink")
    if path.exists():
        if read_bytes(path,PACKAGE_LIMIT)!=data:
            raise ValueError("package destination already exists with different contents")
    else:
        durable_file(path,data)
    if read_bytes(path,PACKAGE_LIMIT)!=data: raise ValueError("package read-back differs")


def distinct(*paths):
    paths=[Path(p) for p in paths]
    if len({p.resolve() for p in paths})!=len(paths):
        raise ValueError("source, destination, journal and package paths must be distinct")
    for i,p in enumerate(paths):
        if p.exists():
            for q in paths[:i]:
                if q.exists() and p.samefile(q): raise ValueError("file paths alias")


def activation_bundle(tx):
    a=tx.activation()
    return {"schema":1,"kind":"walk_activation","session":a["session"],"pair_key":a["key"].hex()}


def validate_activation(a):
    if (type(a) is not dict or set(a)!={"schema","kind","session","pair_key"} or
        type(a["schema"]) is not int or a["schema"]!=1 or a["kind"]!="walk_activation" or
        not hexadecimal(a["pair_key"],64) or type(a["session"]) is not dict):
        raise ValueError("invalid activation package")
    b=a["session"].get("transfer")
    if (type(b) is not dict or set(b)!={"schema","walk_id","departure_sha256"} or
        type(b["schema"]) is not int or b["schema"]!=1 or not hexadecimal(b["walk_id"],32) or
        not hexadecimal(b["departure_sha256"],64) or "host_preview" in a["session"]):
        raise ValueError("activation does not bind a native departure")
    if ("walk_rules" in a["session"] and
        canonical(a["session"]["walk_rules"])!=canonical({"schema":1,"no_sleep":True})):
        raise ValueError("invalid activated walk rules")
    return bytes.fromhex(a["pair_key"]),b


def output_matches(path,digest):
    if Path(path).is_symlink() or sha(read_bytes(path))!=digest:
        raise ValueError("expected committed output copy missing or changed")


def enhancement_options(args):
    """List supported choices; optionally save explicitly selected preferences."""
    if args.save_preferences and not (args.authentic or args.enhancement):
        raise ValueError("saving preferences requires explicit --authentic or --enhancement selection")
    selected=policy(args.enhancement or ())
    if args.preferences:
        selected=load_preferences(args.preferences)
    if args.save_preferences:
        save_preferences(args.save_preferences,selected)
    options=[{"id":item.id,"title":item.title,"description":item.description,
              "enabled":item.id in selected["enabled"],"default":False}
             for item in available()]
    if args.json:
        print(json.dumps({"policy":selected,"options":options},indent=2))
    else:
        print("Enhancements (all off by default; new walks use original rules):")
        for item in options:
            print(f"[{'x' if item['enabled'] else ' '}] {item['id']}: {item['title']} — {item['description']}")
        print("Selection: "+(", ".join(selected["enabled"]) or "Authentic (no enhancements)"))
        if args.save_preferences:
            print("Saved preferences for future walks only.")


def selected_enhancements(args):
    if args.enhancement_preferences:
        return load_preferences(args.enhancement_preferences)["enabled"]
    return policy(args.enhancement or ())["enabled"]


def send(args):
    distinct(args.save,args.out,args.journal,args.activation)
    tx=WalkTransfer(args.journal)
    source=CopySaveSource(args.save,args.out)
    if args.action=="send":
        if any(p.exists() or p.is_symlink() for p in (args.out,args.journal,args.activation)):
            raise ValueError("new departure requires unused output, journal and activation paths")
        now=datetime.now()
        seed=now.hour*3600+now.minute*60+now.second if args.seed is None else args.seed
        if not 0<=seed<86400: raise ValueError("native seed must be seconds since midnight (0-86399)")
        tx.begin(source,args.box,args.slot,args.course,seed=seed,sprite_pack=args.sprite_pack,
                 enhancements=selected_enhancements(args))
    info=tx.status()
    if info["phase"] not in ("departing","walking"):
        raise ValueError("departure no longer active")
    if source.read().hash!=info["source_sha256"]:
        raise ValueError("departure input no longer matches original source")
    tx.deliver_departure(source)
    output_matches(args.out,info["departed_sha256"])
    publish(args.activation,activation_bundle(tx))
    print("Walk rules locked: "+(", ".join(info["enhancements"]["enabled"]) or "Authentic (no enhancements)"))
    print("Departure copy committed. Keep the journal and save files on the host.")
    print("Send ONLY the confidential activation package to the walker.")


def receive(args):
    package=load_json(args.activation)
    validate_activation(package)
    d=args.walker_dir
    if d.is_symlink(): raise ValueError("walker directory must not be a symlink")
    if d.exists():
        if not (d/"activation.json").is_file():
            raise ValueError("existing directory is not this walk's dedicated directory; use a new one")
    else:
        d.mkdir(mode=0o700)
    distinct(args.activation,d/"activation.json",d/"session.json",d/"walker.a",d/"walker.b",
             d/"walker.session.json",d/"walker.return.json")
    publish(d/"activation.json",package)
    publish(d/"session.json",package["session"])
    subprocess.run([str(args.app.resolve()),"--initialize-session","--profile",str(d/"walker"),
                    "--session",str(d/"session.json")],check=True)
    print("Receive initialized a fresh, dedicated walker profile.")
    print("Play with: "+str(args.app)+" --profile "+str(d/"walker"))


def export(args):
    d=args.walker_dir
    package=load_json(d/"activation.json")
    key,b=validate_activation(package)
    distinct(args.out,d/"activation.json",d/"session.json",d/"walker.a",d/"walker.b",
             d/"walker.session.json",d/"walker.return.json")
    subprocess.run([str(args.app.resolve()),"--export-result","--profile",str(d/"walker")],check=True)
    payload=load_json(d/"walker.return.json")
    if (type(payload) is not dict or set(payload)!=RESULT_FIELDS or payload["kind"]!="walk_result" or
        payload["schema"]!=1 or payload["walk_id"]!=b["walk_id"] or
        payload["departure_sha256"]!=b["departure_sha256"]):
        raise ValueError("settled result does not match this activation")
    publish(args.out,authenticate(payload,key))
    print("Transfer only the result package back to the host; keep the sealed walker profile.")


def host_return(args):
    paths=[args.save,args.out,args.journal,args.receipt]
    recovering=args.action=="recover"
    if not recovering: paths.append(args.result)
    distinct(*paths)
    if recovering and not args.forfeit_rewards:
        raise ValueError("recovery forfeits unreturned rewards; use --forfeit-rewards to confirm")
    tx=WalkTransfer(args.journal)
    source=CopySaveSource(args.save,args.out)
    info=tx.status()
    envelope=None if recovering else load_json(args.result)
    kind="recovery" if recovering else "result"
    if info["phase"]=="complete":
        if info.get("return_kind","result")!=kind or (not recovering and
            sha(canonical(envelope))!=info.get("result_hash")):
            raise ValueError("walk already completed by another operation")
        if source.read().hash!=info["return_before"]:
            raise ValueError("completed return input differs")
        output_matches(args.out,info["return_after"])
    else:
        if info["phase"]=="returning" and source.read().hash!=info["return_before"]:
            raise ValueError("staged return input differs")
        if recovering: tx.stage_recovery(source)
        else: tx.stage_return(source,envelope)
    receipt=tx.deliver_return(source)
    info=tx.status()
    output_matches(args.out,info["return_after"])
    publish(args.receipt,receipt)
    print(f"{'Recovered' if recovering else 'Returned'} companion at PC box/slot {info['return_slot']}.")
    print("New save copy verified. Original inputs unchanged; retain the original and journal.")
    if recovering: print("Walk permanently closed in this journal; all unreturned rewards forfeited.")


def ack(args):
    d=args.walker_dir
    package=load_json(d/"activation.json")
    key,b=validate_activation(package)
    receipt=load_json(args.receipt)
    r=verified(receipt,key)
    if (set(r)!={"schema","kind","operation","walk_id","before_sha256","after_sha256"} or
        r["schema"]!=1 or r["kind"]!="save_receipt" or r["operation"]!="return" or
        r["walk_id"]!=b["walk_id"] or not hexadecimal(r["before_sha256"],64) or
        not hexadecimal(r["after_sha256"],64)):
        raise ValueError("receipt does not confirm this walk")
    distinct(args.receipt,d/"walker.ack.json",d/"activation.json")
    lock=d/"walker.desktop-lock"
    lock.mkdir(mode=0o700)
    try:
        publish(d/"walker.ack.json",receipt)
    finally:
        lock.rmdir()
    print("Authenticated host receipt saved. Keep the archive; use a new directory for your next walk.")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    sub=parser.add_subparsers(dest="action",required=True)
    for command in ("send","resume-send","return","recover"):
        p=sub.add_parser(command)
        p.add_argument("save",type=Path,help="disposable source/current HGSS save copy")
        p.add_argument("--out",type=Path,required=True,help="separate new save copy")
        p.add_argument("--journal",type=Path,required=True)
        if command in ("send","resume-send"):
            p.add_argument("--activation",type=Path,required=True)
            if command=="send":
                for name in ("box","slot","course"): p.add_argument("--"+name,type=int,required=True)
                p.add_argument("--seed",type=int)
                p.add_argument("--sprite-pack",type=Path)
                rules=p.add_mutually_exclusive_group()
                rules.add_argument("--enhancement",action="append",choices=[x.id for x in available()],
                                   help="enable a named enhancement (repeat for multiple)")
                rules.add_argument("--authentic",action="store_true",help="disable all optional enhancements (default)")
                rules.add_argument("--enhancement-preferences",type=Path,help="read explicit saved preferences")
        else:
            p.add_argument("--receipt",type=Path,required=True)
            if command=="return": p.add_argument("--result",type=Path,required=True)
            else: p.add_argument("--forfeit-rewards",action="store_true")
    for command in ("receive","export","ack"):
        p=sub.add_parser(command)
        p.add_argument("--walker-dir",type=Path,required=True)
        if command=="receive": p.add_argument("activation",type=Path)
        elif command=="export": p.add_argument("--out",type=Path,required=True)
        else: p.add_argument("receipt",type=Path)
        if command!="ack": p.add_argument("--app",type=Path,required=True)
    p=sub.add_parser("enhancements",help="list or save pre-walk enhancement choices")
    rules=p.add_mutually_exclusive_group()
    rules.add_argument("--enhancement",action="append",choices=[x.id for x in available()])
    rules.add_argument("--authentic",action="store_true")
    rules.add_argument("--preferences",type=Path,help="show the selection from existing preferences")
    p.add_argument("--save-preferences",type=Path,help="save explicitly selected rules for later walks")
    p.add_argument("--json",action="store_true",help="machine-readable options for a graphical picker")
    a=parser.parse_args()
    try:
        if a.action=="enhancements": enhancement_options(a)
        elif a.action in ("send","resume-send"): send(a)
        elif a.action=="receive": receive(a)
        elif a.action=="export": export(a)
        elif a.action=="ack": ack(a)
        else: host_return(a)
    except (OSError,ValueError,KeyError,TypeError,subprocess.CalledProcessError) as e:
        parser.exit(1,f"Transfer stopped: {e}\n")


if __name__=="__main__":
    main()
