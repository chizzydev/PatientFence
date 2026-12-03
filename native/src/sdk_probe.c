#define _QNX_SOURCE 1
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <secpol/secpol.h>
#include <ha/ham.h>
#include <stdio.h>
int main(void){dispatch_t *d=dispatch_create();if(!d)return 2;dispatch_destroy(d);printf("SDK_RESOURCE_MANAGER_LINK=PASS type=%u\n",secpol_type_id());return 0;}
