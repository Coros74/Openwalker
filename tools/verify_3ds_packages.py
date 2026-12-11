#!/usr/bin/env python3
"""Verify the single-title, unencrypted homebrew CIA and embedded 3DSX icon.
Signature authenticity is intentionally not asserted: this is custom homebrew.
"""
import argparse
import hashlib
from pathlib import Path
import struct

TITLE_ID=0x000400000F47A100
def expect(ok,message):
    if not ok: raise ValueError(message)
def align64(n): return (n+63)&~63
def sha(b): return hashlib.sha256(b).digest()
def u32(b,n): return struct.unpack_from("<I",b,n)[0]
def u64(b,n): return struct.unpack_from("<Q",b,n)[0]
def be16(b,n): return struct.unpack_from(">H",b,n)[0]
def be64(b,n): return struct.unpack_from(">Q",b,n)[0]

def verify_3dsx(data,icon):
    expect(data[:4]==b"3DSX","3DSX magic missing")
    expect(len(data)>44 and struct.unpack_from("<H",data,4)[0]>=44,"3DSX extended header missing")
    off,size=struct.unpack_from("<II",data,32)
    expect(size==len(icon) and off+size<=len(data),"3DSX SMDH region invalid")
    expect(data[off:off+size]==icon,"3DSX icon differs from package icon")

def verify_cia(data,icon,banner):
    header,typ,version,cert,ticket,tmd,meta,content_size=struct.unpack_from("<IHHIIIIQ",data)
    expect(header>=0x2020 and header<=len(data),"CIA header bounds")
    expect(data[32]==0x80 and not any(data[33:0x2020]),"expected just CIA content index zero")
    expect(cert>0 and ticket>0 and tmd>0 and content_size>0,"CIA missing required section")
    cert_off=align64(header); ticket_off=align64(cert_off+cert)
    tmd_off=align64(ticket_off+ticket); content_off=align64(tmd_off+tmd)
    content_end=content_off+content_size
    expect(content_end<=len(data) and (meta==0 or align64(content_end)+meta<=len(data)),"CIA section bounds")
    # TMD signature type determines the preceding signature/padding length.
    metadata=data[tmd_off:tmd_off+tmd]
    sig=struct.unpack_from(">I",metadata)[0]
    sig_bytes={0x10000:0x240,0x10001:0x140,0x10002:0x80,
               0x10003:0x240,0x10004:0x140,0x10005:0x80}.get(sig)
    expect(sig_bytes is not None and len(metadata)>=sig_bytes+0x9f4,"TMD signature/header bounds")
    body=metadata[sig_bytes:]
    expect(be64(body,0x4c)==TITLE_ID and be16(body,0x9e)==1,"TMD title/content count mismatch")
    expect(sha(body[0xc4:0x9c4])==body[0xa4:0xc4],"TMD content-info hash mismatch")
    chunk=body[0x9c4:0x9f4]
    expect(be16(chunk,4)==0 and (be16(chunk,6)&1)==0,"CIA content is not index-zero plaintext")
    content=data[content_off:content_end]
    expect(be64(chunk,8)==len(content) and sha(content)==chunk[16:48],"TMD content size/hash mismatch")
    # NCCH is the actual executable installed from the CIA.
    expect(content[0x100:0x104]==b"NCCH","NCCH magic missing")
    expect(u64(content,0x118)==TITLE_ID,"NCCH program ID mismatch")
    expect(content[0x18f]&4,"NCCH unexpectedly encrypted")
    unit=512<<content[0x18e]
    expect(unit<=65536 and u32(content,0x104)*unit==len(content),"NCCH content bounds")
    off=u32(content,0x1a0)*unit; size=u32(content,0x1a4)*unit
    expect(off>0 and size>=512 and off+size<=len(content),"ExeFS bounds invalid")
    exefs=content[off:off+size]
    files={}
    for i in range(10):
        name=exefs[i*16:i*16+8].rstrip(b"\0")
        if not name: continue
        start,length=struct.unpack_from("<II",exefs,i*16+8)
        expect(start+512+length<=len(exefs) and length>0,"ExeFS file bounds invalid")
        actual=exefs[512+start:512+start+length]
        hash_at=0x1e0-32*i
        expect(sha(actual)==exefs[hash_at:hash_at+32],f"ExeFS {name!r} hash mismatch")
        files[name]=actual
    expect(b".code" in files and files.get(b"icon")==icon and files.get(b"banner")==banner,
           "CIA missing its executable, original icon or banner")
    print(f"Verified CIA title {TITLE_ID:016X}: {len(content):,} bytes; TMD/ExeFS hashes verified")

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cia",required=True,type=Path)
    p.add_argument("--3dsx",dest="homebrew",required=True,type=Path)
    p.add_argument("--icon",required=True,type=Path)
    p.add_argument("--banner",required=True,type=Path)
    args=p.parse_args()
    icon=args.icon.read_bytes(); banner=args.banner.read_bytes()
    expect(icon[:4]==b"SMDH" and len(icon)==0x36c0,"invalid SMDH icon")
    # The English SMDH title record begins after the Japanese record.
    # Each language entry is 0x200 bytes: short title, long title, publisher.
    english=icon[8+0x200:8+0x400]
    text=lambda field: field.decode("utf-16-le").split("\0",1)[0]
    expect(text(english[:0x80])=="OpenWalker" and
           text(english[0x180:])=="OpenWalker","incorrect Home Menu branding")
    expect(banner[:4]==b"CBMD","invalid Home Menu banner")
    verify_3dsx(args.homebrew.read_bytes(),icon)
    verify_cia(args.cia.read_bytes(),icon,banner)
    print("Verified embedded 3DSX SMDH and original CIA menu assets")
if __name__=="__main__": main()
