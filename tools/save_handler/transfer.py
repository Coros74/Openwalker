"""Host-owned experimental send/return transaction state machine.

Only generated fixture / separate copy operations are implemented here.
Actual save-source adapters and physical transport are not enabled.
Ordinary reward and supported capture writes are fixture-only. The journal owns private key, complete PK4 and pending image.
"""
import base64
import hmac
from contextlib import contextmanager
import json
import os
from pathlib import Path
import secrets
from datetime import date

from .hgss import HGSSSave, PK4_SIZE
from .capture_fixture import CaptureContext
from .native_fixture import stage_native_departure, return_native_fixture, trainer_identity
from .preview import prepare
from .enhancements import policy, validate_policy, legacy_policy, UNCAPPED_WALKING_XP, NO_SLEEP, WALKING_FRIENDSHIP
from .source import (Mutation, SaveSource, authenticate, verified, canonical, sha,
                     hexadecimal, read_bytes, durable_file)

JOURNAL_LIMIT=2*1024*1024
RESULT_FIELDS={"schema","kind","walk_id","departure_sha256","total_steps","watts",
               "items","captures","friend_gifts"}


def encode_blob(data):
    return base64.b64encode(data).decode("ascii")


def decode_blob(data):
    return base64.b64decode(data,validate=True)


def key_of(record):
    key=record["key"]
    if not hexadecimal(key,64):
        raise ValueError("invalid stored transaction key")
    return bytes.fromhex(key)


def pending(record):
    p=record["pending"]
    mutation=Mutation(p["operation"],record["walk_id"],p["before"],decode_blob(p["image"]))
    if mutation.after!=p["after"]:
        raise ValueError("invalid staged image hash")
    return mutation


def pending_record(m):
    return {"operation":m.operation,"before":m.before,"after":m.after,"image":encode_blob(m.image)}


def enhancement_policy(record):
    """Validate the host's locked departure rules; never read return preferences.

    Legacy schema-1 journals had no policy and always used uncapped XP.
    New schema-2 journals must include a signed policy bound to this walk.
    """
    if record["schema"]==1:
        if "enhancement_rules" in record:
            raise ValueError("legacy journal has unexpected enhancement rules")
        return legacy_policy()
    payload=verified(record.get("enhancement_rules"),key_of(record))
    expected={"schema":1,"kind":"walk_enhancement_rules","walk_id":record["walk_id"],
              "departure_sha256":record["departed_sha256"],"policy":payload.get("policy")}
    if canonical(payload)!=canonical(expected):
        raise ValueError("enhancement rules belong to another walk")
    return validate_policy(payload["policy"])


def friendship_seed(record):
    """A distinct, immutable random stream bound to the host's walk."""
    return hmac.digest(key_of(record),
        b"OpenWalker/HGSS/walking-friendship/v1\0"+bytes.fromhex(record["walk_id"])+
        bytes.fromhex(record["departed_sha256"]),"sha256")


def validate_result(payload,record):
    # All values in a result are data, not permission to write a save. Bind
    # returned reward IDs to the original host-selected route/encounters.
    if (set(payload)!=RESULT_FIELDS or type(payload["schema"]) is not int or
        payload["schema"]!=1 or payload["kind"]!="walk_result" or
        payload["walk_id"]!=record["walk_id"] or
        payload["departure_sha256"]!=record["departed_sha256"]):
        raise ValueError("result belongs to another walk or unsupported schema")
    def bounded(value,maximum):
        return type(value) is int and 0<=value<=maximum
    if not bounded(payload["total_steps"],9999999) or not bounded(payload["watts"],9999):
        raise ValueError("result counters out of range")
    allowed={i["id"] for i in record["session"]["route"]["items"]}
    for field,maximum in (("items",3),("friend_gifts",10),("captures",3)):
        data=payload[field]
        if type(data) is not list or len(data)>maximum:
            raise ValueError("result inventory limit exceeded")
        if field=="captures":
            if not all(bounded(i,2) for i in data):
                raise ValueError("capture index was not selected for this session")
        elif not all(bounded(i,65535) and i in allowed for i in data):
            raise ValueError("result item was not supplied by this route")
    return payload


class WalkTransfer:
    """Single host-owned journal; operations lock and persist before commit.

    Caller must keep the journal and backups until acknowledged return.
    This implementation has no command capable of editing a live save.
    """
    def __init__(self,path):
        self.path=Path(path)
        self.lock=self.path.with_name(self.path.name+".lock")

    @contextmanager
    def locked(self):
        # No automatic stale-lock deletion; a crashed process must be
        # verified stopped before the owner removes its lock.
        fd=os.open(self.lock,os.O_CREAT|os.O_EXCL|os.O_WRONLY,0o600)
        try:
            os.close(fd)
            yield
        finally:
            self.lock.unlink()

    def _load(self):
        def unique(pairs):
            obj={}
            for k,v in pairs:
                if k in obj: raise ValueError("duplicate journal key")
                obj[k]=v
            return obj
        r=json.loads(read_bytes(self.path,JOURNAL_LIMIT),object_pairs_hook=unique)
        if (type(r) is not dict or type(r.get("schema")) is not int or r.get("schema") not in (1,2) or
            not hexadecimal(r.get("walk_id"),32) or r.get("phase") not in
            ("departing","walking","returning","complete")):
            raise ValueError("invalid host journal")
        key_of(r)
        if not hexadecimal(r.get("departed_sha256"),64) or not hexadecimal(r.get("source_sha256"),64):
            raise ValueError("invalid journal departure digest")
        if len(decode_blob(r["original_pk4"]))!=PK4_SIZE:
            raise ValueError("invalid original boxed record")
        binding=r["session"]["transfer"]
        if binding!={"schema":1,"walk_id":r["walk_id"],"departure_sha256":r["departed_sha256"]}:
            raise ValueError("journal session binding differs")
        selected_policy=enhancement_policy(r)
        if NO_SLEEP in selected_policy["enabled"]:
            if canonical(r["session"].get("walk_rules"))!=canonical({"schema":1,"no_sleep":True}):
                raise ValueError("session no-sleep rule differs from the locked policy")
        elif "walk_rules" in r["session"]:
            raise ValueError("unexpected session walk rules")
        def verify_receipt(name,operation,before,after):
            expected={"schema":1,"kind":"save_receipt","operation":operation,
                      "walk_id":r["walk_id"],"before_sha256":before,"after_sha256":after}
            if canonical(verified(r[name],key_of(r)))!=canonical(expected):
                raise ValueError("stored transaction receipt mismatch")
        if r["phase"]!="departing":
            verify_receipt("departure_receipt","departure",r["source_sha256"],r["departed_sha256"])
        if r["phase"]=="complete":
            verify_receipt("return_receipt","return",r["return_before"],r["return_after"])
        if r["phase"] in ("departing","returning"):
            p=pending(r)
            if p.operation!=("departure" if r["phase"]=="departing" else "return"):
                raise ValueError("journal phase/mutation mismatch")
            if p.operation=="departure" and (p.before!=r["source_sha256"] or p.after!=r["departed_sha256"]):
                raise ValueError("journal departure hash mismatch")
            if p.operation=="return" and (p.before!=r["return_before"] or p.after!=r["return_after"]):
                raise ValueError("journal return hash mismatch")
        elif "pending" in r:
            raise ValueError("unexpected pending mutation in journal")
        return r

    def _save(self,r,*,replace):
        data=canonical(r)+b"\n"
        if len(data)>JOURNAL_LIMIT:
            raise ValueError("host journal exceeds size limit")
        durable_file(self.path,data,replace=replace)

    def begin(self,source:SaveSource,box,slot,course,*,seed,sprite_pack=None,enhancements=()):
        """Stage a new outgoing copy; nothing is delivered or activated."""
        selected_policy=policy(enhancements)
        with self.locked():
            if self.path.exists():
                raise ValueError("walk journal already exists")
            snapshot=source.read()
            save=HGSSSave(snapshot.data)
            session=prepare(save,box,slot,course,seed=seed,sprite_pack=sprite_pack)
            staged=stage_native_departure(save,box,slot,course)
            walk_id=secrets.token_hex(16)
            m=Mutation("departure",walk_id,snapshot.hash,staged.data)
            # Native identifiers/PK4 remain in the private journal, while
            # the released session contains only opaque binding and art.
            session.pop("host_preview",None)
            # The walker currently needs only the LCD trainer name; native
            # ID/SID, game and language stay on the host.
            session["trainer"]={"name":session["trainer"]["name"]}
            session["transfer"]={"schema":1,"walk_id":walk_id,"departure_sha256":m.after}
            if NO_SLEEP in selected_policy["enabled"]:
                # Host validates this session rule against the authenticated
                # selection. Default walks keep the original wire document.
                session["walk_rules"]={"schema":1,"no_sleep":True}
            raw=save.mon(box,slot).raw
            prior=save.walker
            record={"schema":2,"phase":"departing","walk_id":walk_id,
                    "key":secrets.token_hex(32),"trainer_id":trainer_identity(save),
                    "original_pk4":encode_blob(raw),"original_box":box,"original_slot":slot,
                    "course":course,"prior_state":prior["state"],"prior_box":prior["original_box"],
                    "prior_course":prior["course"],"source_sha256":m.before,"departed_sha256":m.after,
                    "departure_counter":staged.counter,
                    "native_seed":seed if type(seed) is int and 0<=seed<86400 else None,
                    "session":session,"pending":pending_record(m)}
            rule_payload={"schema":1,"kind":"walk_enhancement_rules","walk_id":walk_id,
                          "departure_sha256":m.after,"policy":selected_policy}
            record["enhancement_rules"]=authenticate(rule_payload,key_of(record))
            self._save(record,replace=False)
            return walk_id

    def activation(self):
        """Return a session only after a verified, durable departure receipt."""
        with self.locked():
            r=self._load()
            if r["phase"]!="walking":
                raise ValueError("walk is not active")
            return {"session":r["session"],"key":key_of(r)}

    def deliver_departure(self,source:SaveSource):
        with self.locked():
            r=self._load()
            if r["phase"]=="walking":
                return r["departure_receipt"]
            if r["phase"]!="departing":
                raise ValueError("departure cannot be committed in this phase")
            m=pending(r)
            receipt=source.commit(m,key_of(r))
            if canonical(verified(receipt,key_of(r)))!=canonical(m.receipt_payload()):
                raise ValueError("unexpected departure receipt")
            r["departure_receipt"]=receipt
            r["phase"]="walking"
            del r["pending"]
            self._save(r,replace=True)
            return receipt

    def status(self):
        """Return only non-secret transaction metadata for the host CLI."""
        with self.locked():
            r=self._load()
            info={k:r[k] for k in ("phase","walk_id","source_sha256","departed_sha256",
                "return_before","return_after","return_slot","capture_slots","result_hash","return_kind") if k in r}
            info["enhancements"]=enhancement_policy(r)
            return info

    def stage_recovery(self,source:SaveSource):
        """Recover original companion without any walk rewards or remote device."""
        with self.locked():
            r=self._load()
            if r["phase"]=="returning" and r.get("return_kind")=="recovery":
                return tuple(r["return_slot"])
            if r["phase"]!="walking":
                raise ValueError("walk already returned, pending, or not active")
            snapshot=source.read()
            save=HGSSSave(snapshot.data)
            if ((save.counter-r["departure_counter"])&0xffffffff)>=0x80000000:
                raise ValueError("current save counter predates departure")
            changed,pos,_=return_native_fixture(save,expected_trainer=r["trainer_id"],
                expected_pk4=decode_blob(r["original_pk4"]),course=r["course"],
                original_box=r["original_box"],original_slot=r["original_slot"],
                prior_state=r["prior_state"],prior_box=r["prior_box"],prior_course=r["prior_course"],
                recovery=True)
            m=Mutation("return",r["walk_id"],snapshot.hash,changed.data)
            r.update(phase="returning",pending=pending_record(m),return_before=m.before,
                return_after=m.after,return_kind="recovery",return_slot=list(pos),capture_slots=[])
            self._save(r,replace=True)
            return pos

    def stage_return(self,source:SaveSource,envelope):
        """Authenticate result, check current game and stage an atomic fixture return."""
        with self.locked():
            r=self._load()
            payload=validate_result(verified(envelope,key_of(r)),r)
            fingerprint=sha(canonical(envelope))
            if r["phase"]=="returning" and r.get("result_hash")==fingerprint:
                return tuple(r["return_slot"])  # exact retry before receipt
            if r["phase"]!="walking":
                raise ValueError("walk already returned, pending, or not active")
            snapshot=source.read()
            save=HGSSSave(snapshot.data)
            # Same counter is allowed for editors that preserve it. Reject
            # older native transactions, including wraparound; current save
            # may otherwise differ from the outbound one as play continues.
            advance=(save.counter-r["departure_counter"])&0xffffffff
            if advance>=0x80000000:
                raise ValueError("current save counter predates departure")
            capture_context=None
            if payload["captures"]:
                capture_context=CaptureContext(r.get("native_seed"),key_of(r),r["session"]["encounters"],date.today())
            enabled=enhancement_policy(r)["enabled"]
            changed,pos,capture_slots=return_native_fixture(save,expected_trainer=r["trainer_id"],
                expected_pk4=decode_blob(r["original_pk4"]),course=r["course"],
                original_box=r["original_box"],original_slot=r["original_slot"],
                prior_state=r["prior_state"],prior_box=r["prior_box"],prior_course=r["prior_course"],
                total_steps=payload["total_steps"],watts=payload["watts"],items=payload["items"],
                friend_gifts=payload["friend_gifts"],captures=payload["captures"],capture_context=capture_context,
                uncapped_walking_xp=UNCAPPED_WALKING_XP in enabled,
                walking_friendship_seed=friendship_seed(r) if WALKING_FRIENDSHIP in enabled else None)
            m=Mutation("return",r["walk_id"],snapshot.hash,changed.data)
            r.update(phase="returning",pending=pending_record(m),
                     return_before=m.before,return_after=m.after,
                     result_hash=fingerprint,return_kind="result",return_slot=list(pos),capture_slots=[list(x) for x in capture_slots])
            self._save(r,replace=True)
            return pos

    def deliver_return(self,source:SaveSource):
        with self.locked():
            r=self._load()
            if r["phase"]=="complete":
                return r["return_receipt"]
            if r["phase"]!="returning":
                raise ValueError("return not staged")
            m=pending(r)
            receipt=source.commit(m,key_of(r))
            if canonical(verified(receipt,key_of(r)))!=canonical(m.receipt_payload()):
                raise ValueError("unexpected return receipt")
            r["return_receipt"]=receipt
            r["phase"]="complete"
            del r["pending"]
            self._save(r,replace=True)
            return receipt
