"""Check MatrixInverse.cpp against independent decimal cofactor arithmetic."""
import csv
import math
import random
import struct
import subprocess
import sys
from decimal import Decimal as D, getcontext

getcontext().prec = 100
I = [1,0,0,0,1,0,0,0,1]
small = [.003,0,0,0,.004,0,0,0,.006]


def mul(a, b):
    return [sum(a[3*i+k]*b[3*k+j] for k in range(3))
            for i in range(3) for j in range(3)]


def norm(a):
    return max(sum(abs(x) for x in a[i:i+3]) for i in (0,3,6))


def diff(a, b):
    return norm([x-y for x, y in zip(a, b)])


def oracle(a):
    if not all(map(math.isfinite, a)):
        return None
    a,b,c,d,e,f,g,h,i = map(D, a)
    adj = [e*i-f*h,c*h-b*i,b*f-c*e,f*g-d*i,a*i-c*g,c*d-a*f,
           d*h-e*g,b*g-a*h,a*e-b*d]
    det = a*adj[0]+b*adj[3]+c*adj[6]
    return [v/det for v in adj] if det else None


def cases(single):
    rng = random.Random(47119)
    x = [1,0,0,0,.8,-.6,0,.6,.8]
    y = [.8,0,.6,0,1,0,-.6,0,.8]
    z = [.8,-.6,0,.6,.8,0,0,0,1]
    yield 'identity', I
    yield 'historical', small
    yield 'X', x
    yield 'Y', y
    yield 'Z', z
    yield 'XYZ', mul(mul(x,y),z)
    yield 'reflection', [-1]+I[1:]
    yield 'pivot', [0,1,0,1,0,0,0,0,1]
    yield 'shear', [1,3,2,0,1,1,0,0,1]
    yield 'zero', [0]*9
    yield 'rank1', [1,2,3,2,4,6,3,6,9]
    yield 'duplicateRows', [1,2,3,1,2,3,4,5,7]
    yield 'duplicateCols', [1,1,3,2,2,4,5,5,8]
    yield 'rank2', [1,2,3,4,5,6,5,7,9]
    yield 'dependentCols', [1,4,5,2,5,7,3,6,9]
    for v in [math.nan, math.inf, -math.inf]:
        yield 'invalid', [v]+I[1:]
    for v in [1e-39,1e-45] if single else [1e-310,5e-324]:
        yield 'overflow', [v*t for t in I]
    for e in [-37,-12,-9,-6,-3,0,3,6,9,12,37]+([] if single else [-300,300]):
        for tag,m in [('scale',I),('scaleSmall',small),('scaleGeneral',[2,3,1,4,-1,5,2,1,4])]:
            yield tag,[float(t)*10.**e for t in m]
    for n in range(2000):
        s = 10.**rng.randint(-12,12)
        r = [rng.uniform(-1,1) for _ in I]
        if n%4==0:
            # Second moments C give inertia trace(C)I-C.
            c = mul(r,[r[j+3*i] for j in range(3) for i in range(3)])
            a = [(sum(c[::4])+.1)*t-u for t,u in zip(I,c)]
            name = 'inertia'
        elif n%4==1:
            a = [v+3*t for v,t in zip(r,I)]
            name = 'general'
        else:
            thin = 10.**(-rng.choice([2,3,4,5,8,11,13,15,17]))
            a = mul(x,mul([thin]+I[1:],z))
            name = 'conditioned'
        yield name,[v*s for v in a]


def main():
    data = []
    for kind in ('float','double'):
        for tag,a in cases(kind=='float'):
            data.append((kind,tag,list(struct.unpack('9f',struct.pack('9f',*a))) if kind=='float' else list(map(float,a))))
    inputs = ''.join(k+' '+' '.join(map(str,a))+'\n' for k,_,a in data)
    def run(exe):
        lines = subprocess.check_output([exe],input=inputs,text=True).splitlines()
        assert len(lines)==len(data)
        return lines
    current = run(sys.argv[1])
    assert current == run(sys.argv[1])
    old = run(sys.argv[2]) if len(sys.argv)>2 else None
    errors = 0
    groups = {}
    w = csv.writer(sys.stdout,lineterminator='\n')
    w.writerow('type case id expected success condition left right relative backward oldLeft passed'.split())
    for n,(kind,tag,a) in enumerate(data):
        single = kind=='float'
        eps = 2.**(-23 if single else -52)
        limit = 3.4028234663852886e38 if single else sys.float_info.max
        ref = oracle(a)
        da = list(map(D,a))
        k = float(norm(da)*norm(ref)) if ref else 0
        want = bool(ref and max(map(abs,ref)) <= D(limit) and k*eps < 1/16)
        ok,*out = map(float,current[n].split())
        passed = want == bool(ok) and all(map(math.isfinite,out))
        l=r=rel=back=legacy=''
        if ok and ref:
            b = list(map(D,out))
            l,r = float(diff(mul(da,b),I)),float(diff(mul(b,da),I))
            rel = float(diff(b,ref)/norm(ref))
            back = max(l,r)/(1+k)
            tol = (1e-5 if single else 1e-12) if k<=32 else 32*k*eps
            passed &= max(l,r,rel)<=tol and back<=32*eps
        if old and ref:
            b = list(map(float,old[n].replace('nan(ind)','nan').split()[1:]))
            legacy = float(diff(mul(da,list(map(D,b))),I)) if all(map(math.isfinite,b)) else 'invalid'
            if tag=='historical':
                passed &= .99999 < legacy < 1
        if tag.startswith('scale') and ok:
            # A[0,0] is nonzero and proportional to the scale in these families.
            unit = [v*a[0] for v in out]
            first = groups.setdefault((kind,tag),unit)
            passed &= diff(unit,first) <= 64*eps*norm(first)
        errors += not passed
        w.writerow([kind,tag,n,int(want),int(ok),k,l,r,rel,back,legacy,int(passed)])
    print(len(data),'cases,',errors,'errors',file=sys.stderr)
    return int(errors!=0)


if __name__=='__main__':
    sys.exit(main())
