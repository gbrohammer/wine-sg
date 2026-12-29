/* ALPC ports within one process (patches/sg/6126): the Windows App SDK's CoreMessagingXP creates
 * its registrar port and connects to it from the same process.
 * A server thread and the main thread (the client) go through: connection request, accept with a
 * port context, synchronous request and reply (the reply sent with the release flag, as
 * CoreMessagingXP sends it), messages in both directions with the release flag (datagrams) and
 * without it (requests, whose reply is queued to the sender), an id-less send on the connection
 * port (it comes back to that port), releasing received messages, a connection that does not
 * allow requests, disconnect and close. Prints KEY=VALUE lines; the server's come last. */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>
#include <string.h>

struct port_message
{
    USHORT data_length, total_length, type, data_info_offset;
    CLIENT_ID client_id;
    ULONG message_id;
    union { SIZE_T client_view_size; ULONG callback_id; } u;
};
struct msgbuf { struct port_message h; char data[200]; };

struct port_attributes
{
    ULONG flags;
    SECURITY_QUALITY_OF_SERVICE qos;
    SIZE_T max_message_length, memory_bandwidth, max_pool_usage, max_section_size, max_view_size,
           max_total_section_size;
    ULONG dup_object_types, reserved;
};

typedef NTSTATUS (WINAPI *create_fn)(HANDLE *, OBJECT_ATTRIBUTES *, void *);
typedef NTSTATUS (WINAPI *connect_fn)(HANDLE *, UNICODE_STRING *, OBJECT_ATTRIBUTES *, void *, ULONG, void *,
                                      struct port_message *, SIZE_T *, void *, void *, LARGE_INTEGER *);
typedef NTSTATUS (WINAPI *accept_fn)(HANDLE *, HANDLE, ULONG, OBJECT_ATTRIBUTES *, void *, void *,
                                     struct port_message *, void *, BOOLEAN);
typedef NTSTATUS (WINAPI *swr_fn)(HANDLE, ULONG, struct port_message *, void *, struct port_message *, SIZE_T *,
                                  void *, LARGE_INTEGER *);
typedef NTSTATUS (WINAPI *disconnect_fn)(HANDLE, ULONG);
typedef NTSTATUS (WINAPI *init_attr_fn)(ULONG, void *, SIZE_T, SIZE_T *);
typedef void *(WINAPI *get_attr_fn)(void *, ULONG);

static create_fn pCreate;
static connect_fn pConnect;
static accept_fn pAccept;
static swr_fn pSwr;
static disconnect_fn pDisconnect;
static init_attr_fn pInitAttr;
static get_attr_fn pGetAttr;
static HANDLE server_port;
static HANDLE server_comm;          /* the server's side of the last connection */
static UNICODE_STRING port_name;
static char server_log[4096];
static LONG done;

#define RELEASE 0x10000   /* ALPC_MSGFLG_RELEASE_MESSAGE */
#define SYNC    0x20000   /* ALPC_MSGFLG_SYNC_REQUEST */

#define LOG(...) do { size_t n = strlen(server_log); snprintf(server_log + n, sizeof(server_log) - n, __VA_ARGS__); } while (0)

static void set_data(struct msgbuf *m, const char *text)
{
    memset(&m->h, 0, sizeof(m->h));
    m->h.data_length = strlen(text) + 1;
    m->h.total_length = sizeof(m->h) + m->h.data_length;
    strcpy(m->data, text);
}

/* a header that names a received message, without data */
static void set_answer(struct msgbuf *m, const struct msgbuf *to)
{
    memset(&m->h, 0, sizeof(m->h));
    m->h.total_length = sizeof(m->h);
    m->h.message_id = to->h.message_id;
    m->h.client_id = to->h.client_id;
}

static void init_port_attributes(struct port_attributes *attrs, ULONG flags)
{
    memset(attrs, 0, sizeof(*attrs));
    attrs->flags = flags;
    attrs->qos.Length = sizeof(attrs->qos);
    attrs->qos.ImpersonationLevel = SecurityImpersonation;
    attrs->qos.ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    attrs->max_message_length = 0x1000;
}

static DWORD WINAPI server(void *arg)
{
    struct msgbuf m, r;
    SIZE_T size;
    HANDLE comm = NULL;
    NTSTATUS status;
    BYTE attrs[256];
    SIZE_T need;
    void **ctx;
    int i;

    for (i = 0; i < 32; i++)
    {
        LARGE_INTEGER timeout;

        /* a waitable port is waited for through its handle: it is signalled while messages
         * wait on it, and a receive that finds none does not wait */
        if (WaitForSingleObject(server_port, 300) == WAIT_TIMEOUT)
        {
            if (!i || done)
            {
                size = sizeof(m);
                timeout.QuadPart = -1000000;
                pInitAttr(0x20000000, attrs, sizeof(attrs), &need);
                LOG("srv_recv_empty=0x%08lx\n", pSwr(server_port, 0, NULL, NULL, &m.h, &size, attrs, &timeout));
            }
            if (done) return 0;
            continue;
        }
        size = sizeof(m);
        timeout.QuadPart = -3000000;
        memset(&m, 0, sizeof(m));
        pInitAttr(0x20000000, attrs, sizeof(attrs), &need);
        status = pSwr(server_port, 0, NULL, NULL, &m.h, &size, attrs, &timeout);
        if (status) { LOG("srv_recv=0x%08lx\n", status); return 0; }
        ctx = pGetAttr(attrs, 0x20000000);
        switch (m.h.type & 0xff)
        {
        case 10: /* connection request */
        {
            struct port_attributes port_attrs;

            LOG("srv_conn=%s\n", m.data);
            init_port_attributes(&port_attrs, 0);
            status = pAccept(&comm, server_port, 0, NULL, &port_attrs, (void *)0xc0ffee, &m.h, NULL, TRUE);
            LOG("srv_accept_%s=0x%08lx\n", m.data, status);
            server_comm = comm;
            break;
        }
        case 1: /* request */
            LOG("srv_req=%s ctx=%p valid=%d\n", m.data, ctx ? ctx[0] : NULL, (((ULONG *)attrs)[1] & 0x20000000) != 0);
            if (!strcmp(m.data, "ping"))
            {
                /* an id-less send on the connection port comes back to it */
                set_data(&r, "self");
                LOG("srv_self=0x%08lx\n", pSwr(server_port, RELEASE, &r.h, NULL, NULL, NULL, NULL, NULL));
                set_data(&r, "pong");
                r.h.message_id = m.h.message_id;
                r.h.client_id = m.h.client_id;
                LOG("srv_reply=0x%08lx\n", pSwr(server_port, RELEASE, &r.h, NULL, NULL, NULL, NULL, NULL));
            }
            else if (!strcmp(m.data, "note"))
            {
                /* to the client through the communication port: a datagram (release flag), a
                 * request; then the reply to its request */
                set_data(&r, "srv-datagram");
                LOG("srv_comm_datagram=0x%08lx\n", pSwr(comm, RELEASE, &r.h, NULL, NULL, NULL, NULL, NULL));
                set_data(&r, "srv-request");
                LOG("srv_comm_request=0x%08lx\n", pSwr(comm, 0, &r.h, NULL, NULL, NULL, NULL, NULL));
                set_data(&r, "noted");
                r.h.message_id = m.h.message_id;
                r.h.client_id = m.h.client_id;
                LOG("srv_reply_note=0x%08lx\n", pSwr(server_port, RELEASE, &r.h, NULL, NULL, NULL, NULL, NULL));
            }
            else if (!strcmp(m.data, "keep"))
            {
                /* a request is released without a reply */
                set_answer(&r, &m);
                LOG("srv_release_request=0x%08lx\n", pSwr(server_port, RELEASE, &r.h, NULL, NULL, NULL, NULL, NULL));
                LOG("srv_release_request_again=0x%08lx\n", pSwr(server_port, RELEASE, &r.h, NULL, NULL, NULL, NULL, NULL));
            }
            break;
        case 3: /* datagram */
            LOG("srv_dgram=%s id=%d\n", m.data, m.h.message_id != 0);
            if (!strcmp(m.data, "relnote"))
            {
                /* a datagram was released when it was received */
                set_answer(&r, &m);
                LOG("srv_release_datagram=0x%08lx\n", pSwr(server_port, RELEASE, &r.h, NULL, NULL, NULL, NULL, NULL));
            }
            else if (!strcmp(m.data, "plainnote"))
            {
                /* the client did not allow requests: nothing can be sent to it */
                set_data(&r, "refused");
                LOG("srv_plain_datagram=0x%08lx\n", pSwr(comm, RELEASE, &r.h, NULL, NULL, NULL, NULL, NULL));
                set_data(&r, "refused");
                LOG("srv_plain_request=0x%08lx\n", pSwr(comm, 0, &r.h, NULL, NULL, NULL, NULL, NULL));
            }
            break;
        default: /* 5 port closed, 6 client died */
            LOG("srv_type=%u ctx=%p\n", m.h.type & 0xff, ctx ? ctx[0] : NULL);
        }
    }
    return 0;
}

/* receive on a port, for up to half a second; a waitable port is waited for through its handle */
static void receive(HANDLE port, const char *key, struct msgbuf *ret, BOOL waitable)
{
    struct msgbuf r;
    SIZE_T size = sizeof(r);
    LARGE_INTEGER timeout;
    NTSTATUS status;

    timeout.QuadPart = -5000000;
    memset(&r, 0, sizeof(r));
    if (ret) *ret = r;
    if (waitable && WaitForSingleObject(port, 500) == WAIT_TIMEOUT)
    {
        printf("%s=none\n", key);
        return;
    }
    status = pSwr(port, 0, NULL, NULL, &r.h, &size, NULL, &timeout);
    if (status) printf("%s=0x%08lx\n", key, status);
    else printf("%s=0x%08lx type=%u id=%d data=%s\n", key, status, r.h.type & 0xff, r.h.message_id != 0, r.data);
    if (ret) *ret = r;
}

int main(void)
{
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    struct port_attributes port_attrs;
    OBJECT_ATTRIBUTES attr;
    struct msgbuf m, r;
    HANDLE client, thread;
    NTSTATUS status;
    SIZE_T size, need = 0;
    LARGE_INTEGER timeout;
    BYTE buf[256];

    pCreate = (void *)GetProcAddress(ntdll, "NtAlpcCreatePort");
    pConnect = (void *)GetProcAddress(ntdll, "NtAlpcConnectPort");
    pAccept = (void *)GetProcAddress(ntdll, "NtAlpcAcceptConnectPort");
    pSwr = (void *)GetProcAddress(ntdll, "NtAlpcSendWaitReceivePort");
    pDisconnect = (void *)GetProcAddress(ntdll, "NtAlpcDisconnectPort");
    pInitAttr = (void *)GetProcAddress(ntdll, "AlpcInitializeMessageAttribute");
    pGetAttr = (void *)GetProcAddress(ntdll, "AlpcGetMessageAttribute");
    printf("exports=%d\n", pCreate && pConnect && pAccept && pSwr && pDisconnect && pInitAttr && pGetAttr);
    if (!pCreate || !pConnect || !pAccept || !pSwr || !pDisconnect || !pInitAttr || !pGetAttr) return 1;

    /* attributes: sizes and placement */
    pInitAttr(0x80000000 | 0x20000000 | 0x02000000, NULL, 0, &need);
    printf("attr_size=%u\n", (unsigned int)need);
    printf("attr_init=0x%08lx\n", pInitAttr(0x80000000 | 0x20000000 | 0x02000000, buf, sizeof(buf), &need));
    printf("attr_ctx_offset=%u\n", (unsigned int)((BYTE *)pGetAttr(buf, 0x20000000) - buf));
    printf("attr_absent=%d\n", pGetAttr(buf, 0x40000000) == NULL);

    /* the port and its first client allow requests and are waitable, as CoreMessagingXP's are */
    RtlInitUnicodeString(&port_name, L"\\BaseNamedObjects\\SgAlpcTest");
    InitializeObjectAttributes(&attr, &port_name, 0, NULL, NULL);
    init_port_attributes(&port_attrs, 0x70000);
    status = pCreate(&server_port, &attr, &port_attrs);
    printf("create=0x%08lx\n", status);
    printf("create_again=0x%08lx\n", pCreate(&client, &attr, &port_attrs));
    thread = CreateThread(NULL, 0, server, NULL, 0, NULL);

    set_data(&m, "hello");
    size = sizeof(m);
    timeout.QuadPart = -50000000;
    status = pConnect(&client, &port_name, NULL, &port_attrs, SYNC, NULL, &m.h, &size, NULL, NULL, &timeout);
    printf("connect=0x%08lx\n", status);

    set_data(&m, "ping");
    size = sizeof(r);
    status = pSwr(client, SYNC, &m.h, NULL, &r.h, &size, NULL, &timeout);
    printf("request=0x%08lx reply_type=%u reply=%s\n", status, r.h.type & 0xff, status ? "" : r.data);
    /* the server's id-less send on the connection port left nothing for the client */
    receive(client, "after_reply", NULL, TRUE);

    /* without the release flag a message is a request: its reply comes to the port's queue */
    set_data(&m, "note");
    printf("send_request=0x%08lx\n", pSwr(client, 0, &m.h, NULL, NULL, NULL, NULL, NULL));
    receive(client, "client_recv1", NULL, TRUE);
    receive(client, "client_recv2", &r, TRUE);
    receive(client, "client_recv3", NULL, TRUE);
    /* the client releases the server's request */
    set_answer(&m, &r);
    printf("client_release_request=0x%08lx\n", pSwr(client, RELEASE, &m.h, NULL, NULL, NULL, NULL, NULL));

    /* with the release flag it is a datagram */
    set_data(&m, "relnote");
    printf("send_datagram=0x%08lx\n", pSwr(client, RELEASE, &m.h, NULL, NULL, NULL, NULL, NULL));
    receive(client, "client_recv4", NULL, TRUE);

    /* a request the server releases without a reply */
    set_data(&m, "keep");
    printf("send_request_keep=0x%08lx\n", pSwr(client, 0, &m.h, NULL, NULL, NULL, NULL, NULL));
    receive(client, "client_recv5", NULL, TRUE);

    printf("disconnect=0x%08lx\n", pDisconnect(client, 0));
    Sleep(400);
    printf("close=0x%08lx\n", NtClose(client));
    Sleep(400);

    /* a client that does not allow requests */
    set_data(&m, "plain");
    size = sizeof(m);
    status = pConnect(&client, &port_name, NULL, NULL, SYNC, NULL, &m.h, &size, NULL, NULL, &timeout);
    printf("connect_plain=0x%08lx\n", status);
    set_data(&m, "plainnote");
    printf("send_datagram_plain=0x%08lx\n", pSwr(client, RELEASE, &m.h, NULL, NULL, NULL, NULL, NULL));
    receive(client, "client_recv6", NULL, FALSE);
    printf("close_plain=0x%08lx\n", NtClose(client));
    Sleep(400);

    /* a client port is closed without a disconnect, and an event gets its handle value: what the server
     * still sends to that client does not signal the event, and the event is no port */
    {
        static HANDLE events[20000];
        HANDLE closed;
        int i, reused = 0;

        init_port_attributes(&port_attrs, 0x60000);
        set_data(&m, "late");
        size = sizeof(m);
        timeout.QuadPart = -30000000;
        status = pConnect(&client, &port_name, NULL, &port_attrs, SYNC, NULL, &m.h, &size, NULL, NULL, &timeout);
        printf("connect_late=0x%08lx\n", status);
        Sleep(200);
        closed = client;
        NtClose(client);
        for (i = 0; i < 20000 && !reused; i++)
            if ((events[i] = CreateEventW(NULL, FALSE, FALSE, NULL)) == closed) reused = 1;
        printf("late_reused=%d\n", reused);
        set_data(&m, "late");
        printf("late_datagram=0x%08lx\n", pSwr(server_comm, RELEASE, &m.h, NULL, NULL, NULL, NULL, NULL));
        if (reused) printf("late_event_signaled=%d\n", WaitForSingleObject(closed, 0) == WAIT_OBJECT_0);
        set_data(&m, "late");
        if (reused) printf("late_send_on_event=0x%08lx\n", pSwr(closed, RELEASE, &m.h, NULL, NULL, NULL, NULL, NULL));
        while (i--) CloseHandle(events[i]);
    }

    InterlockedExchange(&done, 1);
    WaitForSingleObject(thread, 5000);
    printf("%s", server_log);
    {
        UNICODE_STRING missing;
        RtlInitUnicodeString(&missing, L"\\BaseNamedObjects\\SgAlpcNobody");
        timeout.QuadPart = -10000000;
        printf("connect_missing=0x%08lx\n", pConnect(&client, &missing, NULL, NULL, SYNC, NULL, NULL, NULL, NULL, NULL, &timeout));
    }
    return 0;
}
