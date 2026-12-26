"""Check raw OBS output, excluding events truncated by the capture boundaries."""
import pathlib, sys, statistics

NORMAL_NS = 50_000_000
MAX_NS = 80_000_000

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
    # Pair in timeline order so a single edge cannot cover two events.
    assert gates and len(gates)==len(freezes),(path,len(gates),len(freezes))
    delays=[v-g for v,g in zip(freezes,gates)]
    overruns=sum(abs(d)>NORMAL_NS for d in delays)
    print(f'{path.name}: {len(gates)} gates / {len(freezes)} freezes, video minus audio {min(delays)/1e6:.2f}..{max(delays)/1e6:.2f} ms, period {period/1e6:.2f} ms, over 50 ms: {overruns}')
    # Diagnostic only. Keep the pass/fail comparison between real outputs.
    schedule=[int(line.split()[1]) for line in lines if line.startswith('scheduled ')]
    if schedule:
        for channel,edges in [('video',freezes),('audio',gates)]:
            offsets=[(edge-min(schedule,key=lambda t:abs(t-edge)))/1e6 for edge in edges]
            print(f'{path.name}: {channel} minus scheduled (ms):',*(f'{d:.2f}' for d in offsets))
    # At most one exception per capture, so consecutive overruns also fail.
    assert max(map(abs,delays))<=MAX_NS,(path,"over 80 ms",delays)
    assert overruns<=1,(path,"multiple over 50 ms",delays)
if __name__=='__main__':
    for name in sys.argv[1:]:
        measure(pathlib.Path(name))
