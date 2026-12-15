import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import model
shapes=[[]]+[[a] for a in range(4,16)]+[[a,b] for a in range(4,16) for b in range(4,16)]
for kick in (0,1):
  rows=[]
  for sh in shapes:
    try: r=model.model(64,sh,kick)
    except (AssertionError, RecursionError): continue
    rows.append((r['items'],r['slots'],r['all_nonces_sum'],r['deep_items'],r['all_nonces_deep'],r['T'],sh))
  rows.sort(); print('kick',kick,'n_shapes',len(rows),'min',rows[0],'max',rows[-1]); print(' max_step',max(rows,key=lambda x:x[2])); print(' max_deep', max(rows,key=lambda x:x[4]))
