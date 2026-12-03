import hashlib,importlib.util,json,sys,os
from pathlib import Path
p=Path(sys.argv[1]).resolve();D=Path(os.environ.get('PF_EVIDENCE_DIR',str(Path.home()/'Downloads'))).resolve()
assert p.parent==D and p.name.startswith('PatientFence-PUBLIC-LEDGER-') and p.suffix=='.bin'
spec=importlib.util.spec_from_file_location('independent',Path(__file__).resolve().parent/'evidence/ledger_verify.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
r=m.ledger(p)
print(json.dumps({'result':'PASS','source':'FROZEN_R4_INDEPENDENT_ANALYZER','sha256':hashlib.sha256(p.read_bytes()).hexdigest(),'records':r['records'],'entries':r['entries']}))
