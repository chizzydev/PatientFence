#ifndef PF_R4_HOOK_H
#define PF_R4_HOOK_H
#ifdef PF_R4_EVIDENCE
static void r4_hook(const char *stage,const char *patient) {
    const char *selected=getenv("PF_R4_STAGE");
    if(!selected || strcmp(selected,stage) || strcmp(patient,"JORDAN"))return;
    fprintf(stdout,"R4_STAGE=%s patient=%s pid=%d\n",stage,patient,(int)getpid());fflush(stdout);
    for(unsigned i=0;access("/tmp/r4_release",F_OK)!=0;i++){
        struct timespec pause={0,100000000};
        if(i>=600u){fprintf(stderr,"R4_HOOK_TIMEOUT\n");exit(74);}
        while(nanosleep(&pause,&pause)!=0 && errno==EINTR){}
    }
}
#else
#define r4_hook(stage,patient) ((void)0)
#endif
#endif
