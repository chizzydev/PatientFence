export function expectedFailure(error,{offline=false,abortedByLifecycle=false}={}){return offline||abortedByLifecycle&&error==='net::ERR_ABORTED';}
