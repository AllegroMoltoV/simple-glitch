"""Check raw OBS output, excluding events truncated by the capture boundaries."""
import pathlib, sys, statistics

def measure(path):
    lines=path.read_text().splitlines()
    assert lines[-1]=="PASS", path
    video=[]
    gates=[]
    for line in lines:
        parts=line.split()
        if parts[0]=='v':
            video.append((int(parts[1]),parts[2]))
        if parts[0]=='a' and parts[2]=='silent':
            gates.append(int(parts[1]))
    period=statistics.median(b[0]-a[0] for a,b in zip(video,video[1:]))
    # The last unprocessed image is repeated. Detect the first repeated frame.
    freezes=[video[i][0] for i in range(2,len(video)-2)
             if video[i-2][1]!=video[i-1][1] and len({h for _,h in video[i-1:i+3]})==1]
    def inside(t):
        return video[0][0]+period<t<video[-1][0]-3*period
    gates=[t for t in gates if inside(t)]
    freezes=[t for t in freezes if inside(t)]
    if path.stem=='baseline':
        assert not gates and not freezes
        print(f'{path.name}: no events')
        return
    assert gates and freezes,(path,len(gates),len(freezes))
    delays=[(min(freezes,key=lambda v:abs(v-g))-g)/1e6 for g in gates]
    print(f'{path.name}: {len(gates)} gates / {len(freezes)} freezes, video minus audio {min(delays):.2f}..{max(delays):.2f} ms, period {period/1e6:.2f} ms')
    # The audio detector uses a 2 ms gain ramp.
    assert max(abs(d) for d in delays)<=period/1e6+2,delays
    assert all(min(abs(g-v) for g in gates)<=period+2000000 for v in freezes)
if __name__=='__main__':
    for name in sys.argv[1:]:
        measure(pathlib.Path(name))
