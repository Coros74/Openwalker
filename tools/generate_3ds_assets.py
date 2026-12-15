#!/usr/bin/env python3
"""Generate original Home Menu artwork and a short chime, with no dependencies."""
import math
from pathlib import Path
import struct
import sys
import wave
import zlib

INK=(33,59,47)
GREEN=(62,121,84)
LCD=(208,228,181)
LIGHT=(242,249,230)
GOLD=(251,206,116)

def png(path,w,h,pixels):
    def chunk(kind,body):
        return struct.pack(">I",len(body))+kind+body+struct.pack(">I",zlib.crc32(kind+body))
    rows=b"".join(b"\0"+bytes(pixels[y*w*3:(y+1)*w*3]) for y in range(h))
    path.write_bytes(b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,8,2,0,0,0))
        +chunk(b"IDAT",zlib.compress(rows,9))+chunk(b"IEND",b""))

def canvas(w,h,color):
    return list(color)*(w*h)
def rect(p,w,h,x,y,dx,dy,c):
    for yy in range(max(0,y),min(h,y+dy)):
        for xx in range(max(0,x),min(w,x+dx)):
            i=(yy*w+xx)*3;p[i:i+3]=c

def icon():
    w=h=48;p=canvas(w,h,INK)
    rect(p,w,h,3,3,42,42,GREEN)
    rect(p,w,h,7,7,34,26,INK)
    rect(p,w,h,9,9,30,22,LCD)
    # A little round leaf creature, drawn from scratch.
    for y in range(12,29):
        for x in range(10,38):
            dx=(x-24)/10; dy=(y-23)/7
            if dx*dx+dy*dy<=1: rect(p,w,h,x,y,1,1,INK if dx*dx+dy*dy>.72 else GREEN)
    rect(p,w,h,20,21,2,2,INK);rect(p,w,h,27,21,2,2,INK)
    rect(p,w,h,23,14,2,4,INK);rect(p,w,h,25,12,5,3,GREEN)
    for x in (10,21,32): rect(p,w,h,x,36,6,6,GOLD if x==21 else LIGHT)
    return p

FONT={
 'P':["11110","10001","10001","11110","10000","10000","10000"],
 'O':["01110","10001","10001","10001","10001","10001","01110"],
 'K':["10001","10010","10100","11000","10100","10010","10001"],
 'E':["11111","10000","10000","11110","10000","10000","11111"],
 'W':["10001","10001","10001","10101","10101","11011","10001"],
 'A':["01110","10001","10001","11111","10001","10001","10001"],
 'L':["10000","10000","10000","10000","10000","10000","11111"],
 'R':["11110","10001","10001","11110","10100","10010","10001"],
 'X':["10001","10001","01010","00100","01010","10001","10001"],
 'F':["11111","10000","10000","11110","10000","10000","10000"],
 'I':["11111","00100","00100","00100","00100","00100","11111"],
 'N':["10001","11001","10101","10011","10001","10001","10001"],
 'D':["11110","10001","10001","10001","10001","10001","11110"],
 'Y':["10001","10001","01010","00100","00100","00100","00100"],
 ' ':["00000"]*7,
}
def text(p,w,h,x,y,label,scale,color):
    for i,char in enumerate(label):
        for j,row in enumerate(FONT[char]):
            for k,c in enumerate(row):
                if c=="1":rect(p,w,h,x+(i*6+k)*scale,y+j*scale,scale,scale,color)

def main(output):
    output.mkdir(parents=True,exist_ok=True)
    ico=icon();png(output/"icon.png",48,48,ico)
    w,h=256,128;p=canvas(w,h,INK)
    rect(p,w,h,3,3,w-6,h-6,GREEN)
    rect(p,w,h,6,6,w-12,h-12,INK)
    for y in range(48):
        for x in range(48):
            i=(y*48+x)*3
            rect(p,w,h,12+2*x,16+2*y,2,2,ico[i:i+3])
    # Center the current OpenWalker wordmark in the right-hand panel.
    for label,y,scale,color in (("OPEN",29,4,LIGHT),
                                ("WALKER",64,3,LIGHT),
                                ("WALK FIND PLAY",97,1,GOLD)):
        width=(len(label)*6-1)*scale
        text(p,w,h,181-width//2,y,label,scale,color)
    png(output/"banner.png",w,h,p)
    # Original two short notes, intentionally quiet, not game audio.
    rate=22050
    with wave.open(str(output/"banner.wav"),"wb") as wav:
        wav.setnchannels(1);wav.setsampwidth(2);wav.setframerate(rate)
        samples=[]
        for n in range(int(rate*.36)):
            t=n/rate;offset=t%0.18;frequency=660 if t<.18 else 880
            envelope=max(0,min(1,offset/.012,(.18-offset)/.045))
            samples.append(int(1800*envelope*math.sin(2*math.pi*frequency*t)))
        wav.writeframes(struct.pack("<"+"h"*len(samples),*samples))

if __name__=="__main__":
    main(Path(sys.argv[1]))
