// Explicit mode dispatch: hosted execution never imports privileged native modules.
const mode=process.env.PATIENTFENCE_MODE??'native';
if(mode==='hosted-replay'){const {startHosted}=await import('./hosted/server.mjs');startHosted();}
else if(mode==='native'){await import('./native-server.mjs');}
else throw Error('Unknown PatientFence mode; refusing to start.');
