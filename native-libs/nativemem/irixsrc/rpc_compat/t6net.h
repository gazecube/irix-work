/* trusted networking (Trusted IRIX): the RPC code asks for it only when __svc_label_agile is set, which it is not */
#ifndef T6NET_COMPAT
#define T6NET_COMPAT
typedef void *mac_t;
#define tsix_on(s) 0
#define tsix_off(s) 0
#define tsix_get_mac(s, m) 0
#define tsix_set_mac(s, m) 0
#define tsix_set_mac_byrhost(s, a, m) 0
#define tsix_recvfrom_mac(s, b, l, f, a, n, m) recvfrom(s, b, l, f, a, n)
#define tsix_sendto_mac(s, b, l, f, a, n, m) sendto(s, b, l, f, a, n)
#define mac_free(m) ((void)(m))
#define mac_set_proc(m) 0
#define mac_get_proc() ((mac_t)0)
#endif
