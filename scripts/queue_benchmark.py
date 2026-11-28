#!/usr/bin/env python3
"""Paired diagnosis of per-cell mutex queue overhead; keep historical runs intact."""
import argparse
import csv
from datetime import datetime,timezone
import json
import math
from pathlib import Path
import random
import statistics
import subprocess
import sys
from zoneinfo import ZoneInfo
import benchmark as b

ROOT=b.ROOT
BASELINE_COMMIT='0862676dcd3ed62a0e8fe7fa3065cbbbcd3f7834'
VARIANTS=('before','after')


def read_csv(path):
    with path.open(newline='') as f:return list(csv.DictReader(f))


def validate(rows,graph,workers,repeats,first):
    if len(rows)!=2*repeats*len(b.PHASES):raise ValueError('Incomplete paired measurements')
    work=None
    for v,variant in enumerate(VARIANTS):
        selected=[r for r in rows if r['variant']==variant]
        adapted=[dict(r,run=r['pair'],version='pthreads',u='10') for r in selected]
        b.validate_rows(adapted,'parallel','pthreads',workers,repeats,4,graph)
        stable=None
        for r in selected:
            pair=int(r['pair']);position=int(r['position'])
            if position != (1 if (first+pair-1)%2==v else 2):raise ValueError('Wrong alternating order')
            for key,limit in [('serial_error_max',1e-12),('repulsion_error',.01),('z_error',.01)]:
                value=float(r[key])
                if not math.isfinite(value) or not 0<=value<=limit:raise ValueError('Correctness failure')
            counters=tuple(int(r[k]) for k in ('tree_jobs','cells','leaves','max_depth'))
            jobs,cells,leaves,depth=counters
            if not 1<=leaves<=cells or not 0<=depth<=64 or jobs<cells:raise ValueError('Invalid tree counters')
            claims=int(r['tree_expected_claims'])
            if not 1<=claims<=jobs or (variant=='before' and claims!=jobs):raise ValueError('Invalid expected queue claims')
            if stable is not None and stable!=(counters,claims):raise ValueError('Counters vary within variant')
            if work is not None and work!=counters:raise ValueError('Before/after tree work differs')
            stable=(counters,claims);work=counters
    return rows


def summarize(rows):
    groups={}
    for r in rows:groups.setdefault((r['graph'],int(r['threads']),r['phase']),[]).append(r)
    result=[]
    for (graph,workers,phase),group in sorted(groups.items()):
        variants={v:{int(r['pair']):r for r in group if r['variant']==v} for v in VARIANTS}
        if len(group)!=2*len(variants['before']) or variants['before'].keys()!=variants['after'].keys():
            raise ValueError('Missing or duplicate pair')
        item=dict(graph=graph,threads=workers,phase=phase,pairs=len(variants['before']))
        for v,records in variants.items():
            vals=[float(r['seconds']) for r in records.values()]
            if any(not math.isfinite(x) or x<=0 for x in vals):raise ValueError('Invalid timing')
            item.update({v+'_median_seconds':statistics.median(vals),v+'_min_seconds':min(vals),v+'_max_seconds':max(vals)})
        item['speedup_before_over_after']=item['before_median_seconds']/item['after_median_seconds']
        item['median_paired_speedup']=statistics.median(float(r['seconds'])/float(variants['after'][pair]['seconds']) for pair,r in variants['before'].items())
        item['timing_ranges_overlap']=(item['before_min_seconds']<=item['after_max_seconds'] and item['after_min_seconds']<=item['before_max_seconds'])
        item['tree_jobs']=int(group[0]['tree_jobs'])
        for v in VARIANTS:item[v+'_tree_expected_claims']=int(next(iter(variants[v].values()))['tree_expected_claims'])
        result.append(item)
    return result


def report(summary):
    lines=['Pthreads queue batching: paired before/after experiment',
           'Same data, leaf=4, theta=0.5, compiler and numerical kernels.',
           'Median times; speedup = median(before) / median(after). >1 means faster after.',
           '', 'Graph             p   Tree before ms   Tree after ms   Tree speedup   Total before ms   Total after ms   Total speedup']
    for r in summary:
        if r['phase']!='tree_build':continue
        total=next(s for s in summary if (s['graph'],s['threads'],s['phase'])==(r['graph'],r['threads'],'total_phases'))
        lines.append(f"{r['graph']:16s} {r['threads']:2d} {r['before_median_seconds']*1000:16.3f} {r['after_median_seconds']*1000:15.3f} {r['speedup_before_over_after']:13.2f}x {total['before_median_seconds']*1000:17.3f} {total['after_median_seconds']*1000:16.3f} {total['speedup_before_over_after']:14.2f}x")
        lines.append(f"  Tree jobs unchanged: {r['tree_jobs']}; expected queue claims: {r['before_tree_expected_claims']} -> {r['after_tree_expected_claims']}. Min/max ranges overlap: tree={r['timing_ranges_overlap']}, total={total['timing_ranges_overlap']}.")
    lines += ['', 'Expected queue claims are calculated from actual tree levels and the scheduling policy, not measured mutex wait time.',
              'Only grain=1 jobs are batched (up to 32 original jobs/reservation). Arithmetic and callback ranges are unchanged.',
              'All seven numerical outputs agree with the serial oracle; each run also passes the supplied reference checks.',
              'Every measured tree matches the before-version warm-up tree exactly, including point order, topology and centers.',
              'This comparison measures a queue-policy change. It does not isolate mutex waiting from cache or scheduling effects.',
              'Correctness PASS does not require a speedup. Retain regressions and timing variation too.',
              'The candidate remains in experiments/; production src/ and the earlier figures/predictions remain unchanged.']
    return '\n'.join(lines)+'\n'


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--repeats',type=int,default=5)
    parser.add_argument('--graphs',nargs='+',choices=tuple(b.GRAPHS),default=list(b.GRAPHS))
    parser.add_argument('--workers',nargs='+',type=int,default=[1,4,8])
    parser.add_argument('--output-dir',type=Path)
    args=parser.parse_args()
    if not 1<=args.repeats<=1000 or any(p<1 or p>256 for p in args.workers):parser.error('Invalid repeat or worker count')
    if len(set(args.graphs))!=len(args.graphs) or len(set(args.workers))!=len(args.workers):parser.error('Duplicate graph/worker count')
    # Preserve the implementation underlying every previously reported result.
    source=list((ROOT/'src').glob('*.c'))+list((ROOT/'src').glob('*.h'))+list((ROOT/'starter').glob('*.c'))+list((ROOT/'starter').glob('*.h'))
    for p in source:
        rel=str(p.relative_to(ROOT))
        if subprocess.check_output(['git','show',BASELINE_COMMIT+':'+rel],cwd=ROOT)!=p.read_bytes():
            raise ValueError('Production source differs from baseline: '+rel)
    stamp=datetime.now(ZoneInfo('Europe/Athens')).strftime('%Y%m%d-%H%M%S-%f')
    out=(args.output_dir or ROOT/'results/queue-comparison'/('paired-'+stamp)).resolve()
    out.mkdir(parents=True,exist_ok=False);(out/'raw').mkdir();(out/'source-snapshot').mkdir()
    source += list((ROOT/'experiments').glob('*.[ch]'))+[ROOT/'Makefile',Path(__file__).resolve()]
    meta=dict(status='running',started_at=datetime.now(timezone.utc).isoformat(),baseline_commit=BASELINE_COMMIT,
              repetitions=args.repeats,graphs=args.graphs,workers=args.workers,leaf_capacity=4,theta=.5,
              method='One process per graph/worker case; two persistent sleeping pools; one serial oracle; one excluded warm-up per variant; paired alternating before/after order with seeded first variant; validations/freeing outside timers.',
              timing_scope='Same solver phase timers as earlier runs; total is per-run sum. I/O, initial pool creation, warm-up, checks, output and freeing returned arrays excluded.',
              source_sha256={str(p.relative_to(ROOT)):b.digest(p) for p in source},
              data_sha256={str(p.relative_to(ROOT)):b.digest(p) for graph in args.graphs for p in sorted((ROOT/'data').glob(graph+'*.mat'))},
              compiler=b.capture(['cc','--version']),revision=b.capture(['git','rev-parse','HEAD']),
              hardware=b.capture(['sysctl','machdep.cpu.brand_string','hw.physicalcpu','hw.logicalcpu','hw.memsize']),
              power_at_start=b.capture(['pmset','-g','batt']),cases=[])
    for name,p in [('before.c',ROOT/'src/pthread_pool.c'),('after.c',ROOT/'experiments/pthread_pool_batched.c'),('pthread_batch_policy.h',ROOT/'experiments/pthread_batch_policy.h')]:
        (out/'source-snapshot'/name).write_bytes(p.read_bytes())
    b.write_json(out/'metadata.json',meta)
    try:
        build=b.capture(['make','-B','build/queue-benchmark'])
        (out/'build.log').write_text(build['output']+'\n')
        if build['returncode']:raise RuntimeError('Build failed; see build.log')
        binary=ROOT/'build/queue-benchmark';meta['binary_sha256']=b.digest(binary)
        cases=[(g,p) for g in args.graphs for p in args.workers]
        rng=random.Random(20261128);rng.shuffle(cases);all_rows=[]
        for index,(graph,workers) in enumerate(cases,1):
            first=rng.randrange(2);prefix=f'{graph}-p{workers}'
            path=out/'raw'/(prefix+'.csv')
            command=[str(binary),'data/'+graph,str(path),str(workers),str(args.repeats),str(first)]
            print(f'[{index}/{len(cases)}] {graph}, p={workers}, {args.repeats} before/after pairs',flush=True)
            run=b.capture(command);(out/'raw'/(prefix+'-check.txt')).write_text(run['output']+'\n')
            if run['returncode'] or 'Queue comparison checks: PASS' not in run['output']:raise RuntimeError('Numerical validation failed: '+prefix)
            rows=validate(read_csv(path),graph,workers,args.repeats,first)
            all_rows.extend(dict(graph=graph,**r) for r in rows)
            meta['cases'].append(dict(graph=graph,threads=workers,first_after=first,command=command,validation='PASS'))
            b.write_json(out/'metadata.json',meta)
        summary=summarize(all_rows);text=report(summary)
        b.write_csv(out/'raw-timings.csv',all_rows);b.write_csv(out/'summary.csv',summary)
        (out/'summary.txt').write_text(text,encoding='utf-8')
        meta.update(status='complete',finished_at=datetime.now(timezone.utc).isoformat(),power_at_end=b.capture(['pmset','-g','batt']))
        b.write_json(out/'metadata.json',meta)
        print('\n'+text+'\nQueue comparison checks: PASS\nSaved: '+str(out))
    except BaseException as exc:
        meta.update(status='incomplete',error=str(exc));b.write_json(out/'metadata.json',meta);raise


if __name__=='__main__':main()
