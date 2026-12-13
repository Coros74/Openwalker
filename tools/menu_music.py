#!/usr/bin/env python3
"""Private, host-only menu music imports; no walker/session audio payload."""
import argparse
import json
from pathlib import Path
import shutil
import struct

from save_handler.source import canonical, durable_file, read_bytes, sha

MAX_BYTES=64*1024*1024
MAX_SECONDS=20*60


def wave_info(data):
    if len(data)<12 or data[:4]!=b"RIFF" or data[8:12]!=b"WAVE" or struct.unpack_from("<I",data,4)[0]+8!=len(data):
        raise ValueError("expected a complete RIFF/WAVE file")
    cursor=12
    fmt=None
    samples=None
    loop=None
    while cursor<len(data):
        if cursor+8>len(data):raise ValueError("truncated WAVE chunk")
        tag,size=struct.unpack_from("<4sI",data,cursor)
        start=cursor+8
        end=start+size
        cursor=end+(size&1)
        if cursor>len(data):raise ValueError("truncated WAVE payload")
        if tag==b"fmt ":
            if fmt is not None or size<16:raise ValueError("invalid WAVE format chunk")
            fmt=struct.unpack_from("<HHIIHH",data,start)
        elif tag==b"data":
            if samples is not None:raise ValueError("duplicate WAVE data")
            samples=size
        elif tag==b"smpl":
            if size<36:raise ValueError("invalid WAVE sample loop")
            count=struct.unpack_from("<I",data,start+28)[0]
            if count>64 or 36+24*count>size:raise ValueError("invalid WAVE sample loops")
            for i in range(count):
                _,kind,begin,last,fraction,_=struct.unpack_from("<6I",data,start+36+24*i)
                if kind==0 and fraction==0 and loop is None:
                    loop=[begin,last+1] # RIFF smpl ends inclusively; host end is exclusive.
    if fmt is None or samples is None:
        raise ValueError("missing WAVE format or samples")
    tag,channels,rate,byte_rate,align,bits=fmt
    if (tag!=1 or channels not in (1,2) or not 8000<=rate<=96000 or bits not in (8,16,24,32) or
        align!=channels*(bits//8) or byte_rate!=align*rate or samples%align):
        raise ValueError("use mono/stereo uncompressed PCM WAV")
    frames=samples//align
    if not 0<frames<=rate*MAX_SECONDS:raise ValueError("music duration is outside supported bounds")
    if loop is not None and not 0<=loop[0]<loop[1]<=frames:
        raise ValueError("WAVE loop is outside audio samples")
    return {"format":"wav","sample_rate":rate,"channels":channels,
            "sample_frames":frames,"bits_per_sample":bits,"loop":loop}


def mp3_info(data):
    """Validate a complete MPEG Layer III frame stream, not compressed audio samples.

    No decoder dependency here; the future platform playback adapter must
    decode the retained stream. Accept ID3v2.2..2.4 and trailing ID3v1 tags.
    """
    pos=0
    end=len(data)
    if data.startswith(b"ID3"):
        if len(data)<10 or data[3] not in (2,3,4) or any(x&128 for x in data[6:10]):
            raise ValueError("invalid MP3 ID3 header")
        size=0
        for x in data[6:10]:size=(size<<7)|x
        pos=10+size+(10 if data[3]==4 and data[5]&16 else 0)
    if end>=128 and data[end-128:end-125]==b"TAG":end-=128
    count=0
    rate=None
    channels=None
    samples=0
    while pos<end:
        if pos+4>end:raise ValueError("truncated MP3 frame")
        h=int.from_bytes(data[pos:pos+4],"big")
        version=(h>>19)&3
        layer=(h>>17)&3
        index=(h>>12)&15
        freq=(h>>10)&3
        if h>>21!=0x7ff or version==1 or layer!=1 or index in (0,15) or freq==3:
            raise ValueError("expected MPEG Layer III music frames")
        current_rate=(44100,48000,32000)[freq]//(1 if version==3 else 2 if version==2 else 4)
        current_channels=1 if ((h>>6)&3)==3 else 2
        if rate is None:rate,channels=current_rate,current_channels
        if (rate,channels)!=(current_rate,current_channels):
            raise ValueError("MP3 changes sample rate or channel count")
        kbps=((0,32,40,48,56,64,80,96,112,128,160,192,224,256,320)
              if version==3 else (0,8,16,24,32,40,48,56,64,80,96,112,128,144,160))[index]
        size=(144000 if version==3 else 72000)*kbps//rate+((h>>9)&1)
        if size<4 or pos+size>end:raise ValueError("truncated MP3 sample frame")
        pos+=size
        samples+=1152 if version==3 else 576
        count+=1
        if samples>rate*MAX_SECONDS:raise ValueError("music duration is outside supported bounds")
    if count<2:raise ValueError("MP3 has no complete music stream")
    return {"format":"mp3","sample_rate":rate,"channels":channels,
            "sample_frames":samples,"loop":None}


def inspect_audio(data,suffix):
    if not 0<len(data)<=MAX_BYTES:raise ValueError("music file exceeds size limit or is empty")
    if suffix.lower()==".wav":return wave_info(data)
    if suffix.lower()==".mp3":return mp3_info(data)
    raise ValueError("choose a WAV or MP3 music file")


def valid_settings(volume,enabled):
    if type(volume) is not int or not 0<=volume<=100 or type(enabled) is not bool:
        raise ValueError("music volume must be 0-100; enabled must be boolean")


def import_music(source,destination,*,volume=75,enabled=True):
    """Install an immutable track in a new local host directory."""
    valid_settings(volume,enabled)
    src=Path(source)
    dst=Path(destination)
    data=read_bytes(src,MAX_BYTES)
    media=inspect_audio(data,src.suffix)
    filename="track."+media["format"]
    manifest={"schema":1,"file":filename,"sha256":sha(data),"media":media,
              "volume":volume,"enabled":enabled}
    if dst.is_symlink():raise ValueError("music destination is a symlink")
    dst.mkdir(mode=0o700,exist_ok=False)
    try:
        durable_file(dst/filename,data)
        durable_file(dst/"music.json",canonical(manifest)+b"\n")
        if load_music(dst)!=manifest:raise ValueError("music import read-back failed")
    except Exception:
        shutil.rmtree(dst)
        raise
    return manifest


def load_music(folder):
    folder=Path(folder)
    manifest=json.loads(read_bytes(folder/"music.json",16384))
    if (type(manifest) is not dict or set(manifest)!={"schema","file","sha256","media","volume","enabled"}
        or type(manifest["schema"]) is not int or manifest["schema"]!=1
        or manifest["file"] not in ("track.wav","track.mp3")):
        raise ValueError("invalid local music settings")
    valid_settings(manifest["volume"],manifest["enabled"])
    p=folder/manifest["file"]
    if p.is_symlink():raise ValueError("music track must be local to its directory")
    data=read_bytes(p,MAX_BYTES)
    if sha(data)!=manifest["sha256"] or inspect_audio(data,p.suffix)!=manifest["media"]:
        raise ValueError("imported music changed or is invalid")
    return manifest


def configure(folder,*,volume=None,enabled=None):
    folder=Path(folder)
    manifest=load_music(folder)
    if volume is not None:manifest["volume"]=volume
    if enabled is not None:manifest["enabled"]=enabled
    valid_settings(manifest["volume"],manifest["enabled"])
    durable_file(folder/"music.json",canonical(manifest)+b"\n",replace=True)
    return manifest


def main():
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest="action",required=True)
    add=sub.add_parser("import");add.add_argument("source",type=Path);add.add_argument("--out",type=Path,required=True)
    add.add_argument("--volume",type=int,default=75);add.add_argument("--disabled",action="store_true")
    check=sub.add_parser("inspect");check.add_argument("folder",type=Path)
    settings=sub.add_parser("settings");settings.add_argument("folder",type=Path);settings.add_argument("--volume",type=int)
    switch=settings.add_mutually_exclusive_group()
    switch.add_argument("--enable",action="store_true");switch.add_argument("--disable",action="store_true")
    args=p.parse_args()
    try:
        if args.action=="import":result=import_music(args.source,args.out,volume=args.volume,enabled=not args.disabled)
        elif args.action=="inspect":result=load_music(args.folder)
        else:result=configure(args.folder,volume=args.volume,enabled=True if args.enable else False if args.disable else None)
        print(json.dumps(result,indent=2))
    except (OSError,ValueError,TypeError,KeyError) as e:p.exit(1,f"Music import error: {e}\n")


if __name__=="__main__":
    main()
