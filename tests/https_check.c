#include "https_check.h"
#include "psa/crypto.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
int main(int argc,char **argv)
{
    assert(argc==4);
    signal(SIGPIPE,SIG_IGN);
    assert(psa_crypto_init()==PSA_SUCCESS);
    FILE *f=fopen(argv[1],"r");
    char pem[3072]={0};
    assert(f && fread(pem,1,sizeof(pem)-1,f)>0);
    fclose(f);
    return https_check(pem,atoi(argv[2]))!=atoi(argv[3]);
}
