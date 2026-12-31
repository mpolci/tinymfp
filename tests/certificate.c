#include "certificate.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "psa/crypto.h"

int main(void)
{
    assert(psa_crypto_init()==PSA_SUCCESS);
    time_t now=time(NULL);
    identity_t a,b;
    certificate_info_t info;
    assert(certificate_generate(&a,now));
    assert(certificate_generate(&b,now));
    assert(certificate_check(&a,&info,now));
    assert(info.matches && strlen(info.fingerprint)==64);
    assert(strcmp(a.key,b.key) && strcmp(a.pem,b.pem));
    assert(!certificate_check(&a,&info,now+731LL*86400));
    assert(!certificate_check(&a,&info,now-2LL*86400));
    assert(certificate_check(&a,&info,0));
    strcpy(b.key,a.key);
    assert(!certificate_check(&b,&info,now));
    strcat(a.pem,a.key);
    assert(certificate_check(&a,&info,now));
    assert(!strstr(a.pem,"PRIVATE KEY"));
    puts(a.pem);
}
