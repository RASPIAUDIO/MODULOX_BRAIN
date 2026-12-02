import numpy as np, os, sys
T=sys.argv[1]
def load(m): return np.fromfile(f'{T}/pcm_{m}.raw',dtype='<i2').reshape(-1,2).astype(np.float64)
ref=load(240)
sr=44117.65
def seg(x,a,b): return x[len(x)-int((6.8-a)*sr):len(x)-int((6.8-b)*sr),0]
for m in [240,120,80,60,50,45,40,35,30]:
    x=load(m)
    out=[f'mhz={m:3d} frames={len(x)}']
    for name,a,b in [('one_note',2.9,3.7),('eight',4.8,6.5)]:
        r=seg(ref,a,b); y=seg(x,a,b)
        n=min(len(r),len(y)); r=r[:n]; y=y[:n]
        # best lag alignment via FFT xcorr
        f=np.fft.rfft(r,2*n)*np.conj(np.fft.rfft(y,2*n)); c=np.fft.irfft(f)
        k=int(np.argmax(c)); lag=k if k<n else k-2*n
        corr=c[k]/(np.linalg.norm(r)*np.linalg.norm(y)+1e-9)
        # spectral distance
        R=np.abs(np.fft.rfft(r*np.hanning(n))); Y=np.abs(np.fft.rfft(y*np.hanning(n)))
        sd=np.linalg.norm(R-Y)/np.linalg.norm(R)
        # click detector: max sample-to-sample jump relative to ref
        out.append(f'{name}: rms={y.std():7.1f} (ref {r.std():7.1f}) lag={lag:6d} xcorr={corr:.4f} specdiff={sd:.3f} maxjump={np.abs(np.diff(y)).max():.0f} (ref {np.abs(np.diff(r)).max():.0f})')
    print(' | '.join(out))
