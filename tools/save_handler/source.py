"""Transport-neutral snapshots and authenticated save commit receipts.

CopySaveSource is a test adapter: it never updates the input file and
does not represent a connected cartridge, emulator, or remote adapter.
"""
from __future__ import annotations
from dataclasses import dataclass
from hashlib import sha256
import hmac
import json
import os
from pathlib import Path
import tempfile
from typing import Protocol

MAX_SAVE_BYTES = 32*1024*1024


def sha(data):
    return sha256(data).hexdigest()


def hexadecimal(value, length):
    return isinstance(value,str) and len(value)==length and all(c in "0123456789abcdef" for c in value)


def canonical(value):
    return json.dumps(value,sort_keys=True,separators=(",",":"),ensure_ascii=True,
                      allow_nan=False).encode("ascii")


def authenticate(payload, key):
    if len(key)!=32:
        raise ValueError("expected 256-bit session key")
    return {"payload":payload,"hmac_sha256":hmac.new(key,canonical(payload),sha256).hexdigest()}


def verified(envelope,key):
    if (type(envelope) is not dict or set(envelope)!={"payload","hmac_sha256"} or
        type(envelope["payload"]) is not dict or not hexadecimal(envelope["hmac_sha256"],64)):
        raise ValueError("malformed authenticated envelope")
    expected=authenticate(envelope["payload"],key)
    if not hmac.compare_digest(expected["hmac_sha256"],envelope["hmac_sha256"]):
        raise ValueError("invalid transaction authentication")
    return envelope["payload"]


@dataclass(frozen=True)
class Snapshot:
    data: bytes
    def __post_init__(self):
        if type(self.data) is not bytes or not 1<=len(self.data)<=MAX_SAVE_BYTES:
            raise ValueError("invalid native save snapshot length")
    @property
    def hash(self):
        return sha(self.data)


@dataclass(frozen=True)
class Mutation:
    operation: str
    walk_id: str
    before: str
    image: bytes
    def __post_init__(self):
        if (self.operation not in ("departure","return") or not hexadecimal(self.walk_id,32)
            or not hexadecimal(self.before,64)):
            raise ValueError("invalid native mutation identity")
        Snapshot(self.image)
        if self.before==self.after:
            raise ValueError("mutation must change the native save")
    @property
    def after(self):
        return sha(self.image)

    def receipt_payload(self):
        return {"schema":1,"kind":"save_receipt","operation":self.operation,
                "walk_id":self.walk_id,"before_sha256":self.before,"after_sha256":self.after}


class SaveSource(Protocol):
    """A device adapter supplies bytes and commits conditional replacements.

    commit() must compare the current source hash, preserve a recovery copy,
    durably write and read back the exact replacement, then authenticate
    the receipt. Repeated identical commits return the same receipt; a
    conflicting or changed destination must fail. Actual adapters need an
    authenticated confidential channel for session-key delivery.
    """
    def read(self) -> Snapshot: ...
    def commit(self, mutation:Mutation, key:bytes) -> dict: ...


def read_bytes(path,limit=MAX_SAVE_BYTES):
    with Path(path).open("rb") as f:
        data=f.read(limit+1)
    if len(data)>limit:
        raise ValueError("file exceeds maximum length")
    return data


def sync_parent(path):
    if os.name!="nt":
        # On native POSIX filesystem, fsync both data and directory entry.
        fd=os.open(Path(path).parent,os.O_RDONLY)
        try: os.fsync(fd)
        finally: os.close(fd)


def durable_file(path,data,*,replace=False):
    """Write+flush, then atomically publish. No overwrite unless requested."""
    path=Path(path)
    with tempfile.NamedTemporaryFile(dir=path.parent,prefix=".pwx-",delete=False) as f:
        temp=Path(f.name)
        try:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        except Exception:
            f.close()
            temp.unlink(missing_ok=True)
            raise
    try:
        if replace:
            os.replace(temp,path)
        else:
            # Same filesystem; an existing destination is never replaced.
            # An unsupported hard-link filesystem fails closed.
            os.link(temp,path)
        sync_parent(path)
    finally:
        temp.unlink(missing_ok=True)


class CopySaveSource:
    """Explicit experimental input -> separate output copy adapter."""
    def __init__(self,input_path,output_path):
        self.input=Path(input_path)
        self.output=Path(output_path)
        if self.input.resolve()==self.output.resolve() or self.output.is_symlink():
            raise ValueError("copy adapter requires a separate output file")
        if self.output.exists() and self.input.samefile(self.output):
            raise ValueError("output aliases input save")
    def read(self):
        return Snapshot(read_bytes(self.input))
    def commit(self,mutation,key):
        # An earlier identical output may have been written before the
        # host persisted the receipt. Verify the bytes instead of doubling.
        if self.output.is_symlink():
            raise ValueError("output must not be a symlink")
        if self.output.exists():
            if self.input.samefile(self.output):
                raise ValueError("output aliases input save")
            if self.output.is_file() and Snapshot(read_bytes(self.output)).hash==mutation.after:
                return authenticate(mutation.receipt_payload(),key)
            raise ValueError("output already exists with different contents")
        if self.read().hash!=mutation.before:
            raise ValueError("source save changed since transaction staging")
        durable_file(self.output,mutation.image)
        if Snapshot(read_bytes(self.output)).hash!=mutation.after:
            raise ValueError("committed copy read-back mismatch")
        return authenticate(mutation.receipt_payload(),key)
