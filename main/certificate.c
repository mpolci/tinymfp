#include "certificate.h"
#include <stdio.h>
#include <string.h>
#include "psa/crypto.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/oid.h"
#include "mbedtls/pem.h"
#include "mbedtls/platform_util.h"

static bool utc(char out[15],time_t t)
{
    struct tm tm;
    return gmtime_r(&t,&tm) && strftime(out,15,"%Y%m%d%H%M%S",&tm)==14;
}

bool certificate_generate(identity_t *id,time_t now)
{
    bool ok=false;
    memset(id,0,sizeof(*id));
    char start[15],end[15];
    if (!utc(start,now-86400) || !utc(end,now+729LL*86400)) return false;
    psa_key_attributes_t attrs=PSA_KEY_ATTRIBUTES_INIT;
    mbedtls_svc_key_id_t key=MBEDTLS_SVC_KEY_ID_INIT;
    mbedtls_pk_context pk;
    mbedtls_x509write_cert crt;
    mbedtls_pk_init(&pk);
    mbedtls_x509write_crt_init(&crt);
    psa_set_key_type(&attrs,PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attrs,256);
    psa_set_key_usage_flags(&attrs,PSA_KEY_USAGE_EXPORT|PSA_KEY_USAGE_SIGN_HASH);
    psa_set_key_algorithm(&attrs,PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    uint8_t serial[16],ip[]={192,168,4,1};
    mbedtls_x509_san_list setup={.node={.type=MBEDTLS_X509_SAN_IP_ADDRESS,
        .san.unstructured_name={.p=ip,.len=sizeof(ip)}}};
    mbedtls_x509_san_list dns={.node={.type=MBEDTLS_X509_SAN_DNS_NAME,
        .san.unstructured_name={.p=(unsigned char *)TLS_HOST,.len=sizeof(TLS_HOST)-1}},.next=&setup};
    if (psa_generate_key(&attrs,&key)!=PSA_SUCCESS ||
        mbedtls_pk_copy_from_psa(key,&pk) ||
        psa_generate_random(serial,sizeof(serial))!=PSA_SUCCESS) goto done;
    serial[0]=(serial[0]&0x7f)|1;
    mbedtls_x509write_crt_set_version(&crt,MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&crt,MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&crt,&pk);
    mbedtls_x509write_crt_set_issuer_key(&crt,&pk);
    if (mbedtls_x509write_crt_set_serial_raw(&crt,serial,sizeof(serial)) ||
        mbedtls_x509write_crt_set_subject_name(&crt,"CN=" TLS_HOST) ||
        mbedtls_x509write_crt_set_issuer_name(&crt,"CN=" TLS_HOST) ||
        mbedtls_x509write_crt_set_validity(&crt,start,end) ||
        mbedtls_x509write_crt_set_basic_constraints(&crt,0,-1) ||
        mbedtls_x509write_crt_set_key_usage(&crt,MBEDTLS_X509_KU_DIGITAL_SIGNATURE) ||
        mbedtls_x509write_crt_set_subject_alternative_name(&crt,&dns) ||
        mbedtls_x509write_crt_pem(&crt,(unsigned char *)id->pem,sizeof(id->pem)) ||
        mbedtls_pk_write_key_pem(&pk,(unsigned char *)id->key,sizeof(id->key))) goto done;
    id->generated=1;
    ok=true;
done:
    mbedtls_x509write_crt_free(&crt);
    mbedtls_pk_free(&pk);
    psa_destroy_key(key);
    psa_reset_key_attributes(&attrs);
    if (!ok) mbedtls_platform_zeroize(id,sizeof(*id));
    return ok;
}

static bool iso(char out[21],mbedtls_x509_time t)
{
    return snprintf(out,21,"%04d-%02d-%02dT%02d:%02d:%02dZ",
                    t.year,t.mon,t.day,t.hour,t.min,t.sec)==20;
}

// Re-encode the parsed leaf before allowing any download. Never serve
// bytes from the upload, which could contain a pasted private key.
bool certificate_check(identity_t *id,certificate_info_t *info,time_t upload_time)
{
    memset(info,0,sizeof(*info));
    if (id->pem[sizeof(id->pem)-1] || id->key[sizeof(id->key)-1] ||
        strncmp(id->pem,"-----BEGIN CERTIFICATE-----",27)) return false;
    mbedtls_x509_crt crt;
    mbedtls_pk_context key;
    mbedtls_x509_crt_init(&crt);
    mbedtls_pk_init(&key);
    bool ok=false;
    unsigned char hash[32];
    size_t n;
    psa_key_attributes_t attrs=PSA_KEY_ATTRIBUTES_INIT;
    if (mbedtls_x509_crt_parse(&crt,(unsigned char *)id->pem,strlen(id->pem)+1) ||
        crt.next || mbedtls_pk_parse_key(&key,(unsigned char *)id->key,strlen(id->key)+1,NULL,0) ||
        mbedtls_pk_check_pair(&crt.pk,&key) ||
        mbedtls_pk_get_psa_attributes(&key,PSA_KEY_USAGE_SIGN_HASH,&attrs) ||
        psa_get_key_type(&attrs)!=PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1) ||
        psa_get_key_bits(&attrs)!=256 ||
        mbedtls_x509_crt_check_key_usage(&crt,MBEDTLS_X509_KU_DIGITAL_SIGNATURE) ||
        mbedtls_x509_crt_check_extended_key_usage(&crt,MBEDTLS_OID_SERVER_AUTH,
                                                  MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH)) ||
        !iso(info->start,crt.valid_from) || !iso(info->end,crt.valid_to)) goto done;
    for (const mbedtls_x509_sequence *s=&crt.subject_alt_names;s;s=s->next) {
        if (s->buf.tag==(0x80|MBEDTLS_X509_SAN_DNS_NAME) && s->buf.len==sizeof(TLS_HOST)-1 &&
            !memcmp(s->buf.p,TLS_HOST,sizeof(TLS_HOST)-1)) info->matches=true;
    }
    // Existing identities stay accessible for renewal even when expired.
    if (upload_time) {
        char now[21];
        struct tm tm;
        if (!info->matches || !gmtime_r(&upload_time,&tm) ||
            strftime(now,sizeof(now),"%Y-%m-%dT%H:%M:%SZ",&tm)!=20 ||
            strcmp(now,info->start)<0 || strcmp(now,info->end)>=0) goto done;
    }
    if (psa_hash_compute(PSA_ALG_SHA_256,crt.raw.p,crt.raw.len,hash,sizeof(hash),&n)!=PSA_SUCCESS ||
        n!=sizeof(hash)) goto done;
    for (unsigned i=0;i<32;i++) snprintf(info->fingerprint+i*2,3,"%02X",hash[i]);
    if (mbedtls_x509_dn_gets(info->issuer,sizeof(info->issuer),&crt.issuer)<0)
        strcpy(info->issuer,"...");
    for (char *p=info->issuer;*p;p++)
        if (*p<32 || *p>126 || *p=='"' || *p=='\\') *p='?';
    mbedtls_platform_zeroize(id->pem,sizeof(id->pem));
    if (mbedtls_pem_write_buffer("-----BEGIN CERTIFICATE-----\n","-----END CERTIFICATE-----\n",
        crt.raw.p,crt.raw.len,(unsigned char *)id->pem,sizeof(id->pem),&n)) goto done;
    ok=true;
done:
    psa_reset_key_attributes(&attrs);
    mbedtls_pk_free(&key);
    mbedtls_x509_crt_free(&crt);
    return ok;
}
