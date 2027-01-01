// Startup-only probe of the local server. Pin the exact staged leaf, since
// a user-supplied certificate need not include its issuing CA.
#include "https_check.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include <string.h>
#ifdef ESP_PLATFORM
#include "lwip/sockets.h"
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

static int transmit(void *ctx,const unsigned char *p,size_t n)
{
    return send(*(int *)ctx,p,n,0);
}

static int receive_bytes(void *ctx,unsigned char *p,size_t n)
{
    return recv(*(int *)ctx,p,n,0);
}

static int verify_local(void *ctx,mbedtls_x509_crt *peer,int depth,uint32_t *flags)
{
    const mbedtls_x509_crt *expected=ctx;
    if (depth || peer->raw.len!=expected->raw.len ||
        memcmp(peer->raw.p,expected->raw.p,peer->raw.len)) return MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
    // The local pin supplies trust. Preserve name, usage and other checks.
    *flags &= ~MBEDTLS_X509_BADCERT_NOT_TRUSTED;
    return 0;
}

bool https_check(const char *pem,unsigned port)
{
    int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if (fd<0) return false;
    bool ok=false;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config cfg;
    mbedtls_x509_crt leaf;
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&cfg);
    mbedtls_x509_crt_init(&leaf);
    struct timeval timeout={.tv_sec=6};
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(port),
                             .sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    if (setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout)) ||
        setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout)) ||
        connect(fd,(struct sockaddr *)&addr,sizeof(addr)) ||
        mbedtls_x509_crt_parse(&leaf,(const unsigned char *)pem,strlen(pem)+1) ||
        mbedtls_ssl_config_defaults(&cfg,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT)) goto done;
    mbedtls_ssl_conf_authmode(&cfg,MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&cfg,&leaf,NULL);
    mbedtls_ssl_conf_verify(&cfg,verify_local,&leaf);
    if (mbedtls_ssl_setup(&ssl,&cfg) || mbedtls_ssl_set_hostname(&ssl,TLS_HOST)) goto done;
    mbedtls_ssl_set_bio(&ssl,&fd,transmit,receive_bytes,NULL);
    if (mbedtls_ssl_handshake(&ssl) || mbedtls_ssl_get_verify_result(&ssl)) goto done;
    static const unsigned char request[]="GET /health HTTP/1.1\r\nHost: " TLS_HOST "\r\nConnection: close\r\n\r\n";
    if (mbedtls_ssl_write(&ssl,request,sizeof(request)-1)!=sizeof(request)-1) goto done;
    unsigned char status[12];
    for (size_t used=0;used<sizeof(status);) {
        int count=mbedtls_ssl_read(&ssl,status+used,sizeof(status)-used);
        // TLS 1.3 may process session tickets before the HTTP response.
        if (count==MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET ||
            count==MBEDTLS_ERR_SSL_WANT_READ || count==MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (count<=0) goto done;
        used+=count;
    }
    ok=!memcmp(status,"HTTP/1.1 200",sizeof(status));
done:
    close(fd);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&cfg);
    mbedtls_x509_crt_free(&leaf);
    return ok;
}
