/* Spruce - system color-scheme detection for the built-in themes
 *
 * sp_theme_from_system() returns the built-in theme matching the OS
 * color-scheme preference. Detection is deliberately dependency-free:
 *
 *   Linux:   one-shot D-Bus read of the XDG desktop portal setting
 *            org.freedesktop.appearance / color-scheme, spoken directly
 *            over the session bus socket (no D-Bus library needed).
 *   Windows: HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\
 *            Personalize "AppsUseLightTheme" (Windows 10 1809+).
 *   macOS:   NSGlobalDomain "AppleInterfaceStyle" == "Dark" (10.14+).
 *
 * When nothing can be read (no portal, older OS, no session bus) the
 * answer falls back to dark, spruce's default look.
 */
#if !defined(_WIN32) && !defined(__APPLE__)
/* internal.h pulls in libc headers; POSIX visibility has to be requested
 * before the first system include, so it is defined up here. */
#  define _POSIX_C_SOURCE 200809L
#endif

#include "internal.h"

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#elif defined(__APPLE__)
#  include <CoreFoundation/CoreFoundation.h>
#else
#  include <errno.h>
#  include <stddef.h>
#  include <stdint.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <sys/types.h>
#  include <sys/un.h>
#  include <unistd.h>
#endif

/* ------------------------------------------------------------------ */
/* Windows                                                             */
/* ------------------------------------------------------------------ */
#if defined(_WIN32)
static bool sp__win32_prefers_dark(void) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
        DWORD value = 0, size = sizeof(value), type = 0;
        LONG ok = RegQueryValueExW(key, L"AppsUseLightTheme", NULL, &type,
                                   (BYTE *)&value, &size);
        RegCloseKey(key);
        if (ok == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(value))
            return value == 0;   /* AppsUseLightTheme = 0: apps run dark */
    }
    return true;                 /* unreadable: fall back to dark */
}
#endif

/* ------------------------------------------------------------------ */
/* macOS                                                               */
/* ------------------------------------------------------------------ */
#if defined(__APPLE__)
static bool sp__macos_prefers_dark(void) {
    CFTypeRef style = CFPreferencesCopyValue(
        CFSTR("AppleInterfaceStyle"), CFSTR("NSGlobalDomain"),
        kCFPreferencesCurrentUser, kCFPreferencesAnyHost);
    if (!style)
        return false;            /* key absent: light mode */
    bool dark = false;
    if (CFGetTypeID(style) == CFStringGetTypeID())
        dark = (CFStringCompare((CFStringRef)style, CFSTR("Dark"), 0)
                == kCFCompareEqualTo);
    CFRelease(style);
    return dark;
}
#endif

/* ------------------------------------------------------------------ */
/* Linux (and other portal-capable systems): XDG desktop portal        */
/*                                                                     */
/* Minimal read-only D-Bus client: connect to the session bus, EXTERNAL */
/* SASL auth, Hello, then the portal METHOD_CALL, parse the variant    */
/* reply. Tested end-to-end against the reference dbus-daemon.        */
/* ------------------------------------------------------------------ */
#if !defined(_WIN32) && !defined(__APPLE__)

#define SP_DBUS_MAX 1024

/* D-Bus message types */
#define SP_DBUS_METHOD_CALL   1
#define SP_DBUS_METHOD_RETURN 2
#define SP_DBUS_ERROR         3
#define SP_DBUS_SIGNAL        4

typedef struct {
    uint8_t buf[SP_DBUS_MAX];
    size_t len;
    int fail;
} SpDbusBuf;

static void sp__dbuf_put(SpDbusBuf *w, const void *data, size_t len) {
    if (w->fail)
        return;
    if (len > SP_DBUS_MAX - w->len) {
        w->fail = 1;
        return;
    }
    memcpy(w->buf + w->len, data, len);
    w->len += len;
}

static void sp__dbuf_u8(SpDbusBuf *w, uint8_t v) {
    sp__dbuf_put(w, &v, 1);
}

static void sp__dbuf_u32(SpDbusBuf *w, uint32_t v) {
    uint8_t b[4] = { (uint8_t)(v & 0xffu), (uint8_t)((v >> 8) & 0xffu),
                     (uint8_t)((v >> 16) & 0xffu), (uint8_t)((v >> 24) & 0xffu) };
    sp__dbuf_put(w, b, 4);
}

static void sp__dbuf_pad(SpDbusBuf *w, size_t align) {
    static const uint8_t zero[8] = { 0 };
    while (w->len % align)
        sp__dbuf_put(w, zero, 1);
}

/* Strings are written as length + bytes + NUL. Alignment padding is
 * emitted BEFORE each following item, never after the string: trailing
 * padding after the last element of an array must not be counted in
 * the array length (it is message padding), and dbus-daemon rejects
 * messages that get this wrong. */
static void sp__dbuf_string(SpDbusBuf *w, const char *s) {
    size_t len = strlen(s);
    sp__dbuf_u32(w, (uint32_t)len);
    sp__dbuf_put(w, s, len + 1);  /* include trailing NUL */
}

/* One header field: struct(byte code, variant). The caller aligns to
 * 8 first; field structs are 8-aligned in the message stream. The
 * string value is padded into place before it is written. */
static void sp__dbus_field_string(SpDbusBuf *w, uint8_t code, char vtype,
                                  const char *value) {
    sp__dbuf_pad(w, 8);
    sp__dbuf_u8(w, code);
    sp__dbuf_u8(w, 1);           /* variant signature length ("s" / "o") */
    sp__dbuf_u8(w, (uint8_t)vtype);
    sp__dbuf_pad(w, 4);          /* the string value is 4-aligned */
    sp__dbuf_string(w, value);
}

/* Header field with a 'g' signature value. Variant values are padded
 * to 4, and signature strings are NUL-terminated like every other
 * string on the wire - dbus-daemon disconnects clients that omit
 * either. */
static void sp__dbus_field_signature(SpDbusBuf *w, uint8_t code, const char *sig) {
    sp__dbuf_pad(w, 8);
    sp__dbuf_u8(w, code);
    sp__dbuf_u8(w, 1);           /* variant signature is "g" */
    sp__dbuf_u8(w, 'g');
    sp__dbuf_pad(w, 4);          /* variant values are at least 4-aligned */
    sp__dbuf_u8(w, (uint8_t)strlen(sig));
    sp__dbuf_put(w, sig, strlen(sig));
    sp__dbuf_u8(w, 0);           /* signatures are NUL-terminated */
}

/* send()/recv() loops with EINTR retry. MSG_NOSIGNAL: a dead peer must
 * not kill the process with SIGPIPE. */
static int sp__dbus_send_all(int fd, const void *buf, size_t len) {
    const uint8_t *p = buf;
    while (len > 0) {
        ssize_t r = send(fd, p, len, MSG_NOSIGNAL);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return 0;
        }
        p += r;
        len -= (size_t)r;
    }
    return 1;
}

static int sp__dbus_recv_all(int fd, void *buf, size_t len) {
    uint8_t *p = buf;
    while (len > 0) {
        ssize_t r = recv(fd, p, len, 0);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return 0;
        }
        if (r == 0)
            return 0;            /* EOF */
        p += r;
        len -= (size_t)r;
    }
    return 1;
}

static int sp__dbus_skip(int fd, size_t len) {
    uint8_t scratch[64];
    while (len > 0) {
        size_t chunk = len < sizeof(scratch) ? len : sizeof(scratch);
        if (!sp__dbus_recv_all(fd, scratch, chunk))
            return -1;
        len -= chunk;
    }
    return 0;
}

static uint32_t sp__le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Read one SASL reply line (used only during auth). */
static int sp__dbus_read_line(int fd, char *out, size_t cap) {
    size_t n = 0;
    while (n + 1 < cap) {
        char c;
        ssize_t r = recv(fd, &c, 1, 0);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (r == 0)
            return -1;           /* EOF */
        if (c == '\n')
            break;
        out[n++] = c;
    }
    out[n] = '\0';
    if (n > 0 && out[n - 1] == '\r')
        out[n - 1] = '\0';
    return 0;
}

/* Connect to the session bus. Understands "unix:path=..." and
 * "unix:abstract=..." entries of DBUS_SESSION_BUS_ADDRESS (the first
 * unix transport wins); with no address exported, falls back to the
 * standard $XDG_RUNTIME_DIR/bus location. */
static int sp__dbus_connect_unix(const char *path, size_t len, int abstract_socket) {
    struct sockaddr_un sa;
    socklen_t addr_len;

    if (len >= sizeof(sa.sun_path))
        return -1;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    if (abstract_socket) {
        sa.sun_path[0] = '\0';
        memcpy(sa.sun_path + 1, path, len);
        addr_len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + len);
    } else {
        memcpy(sa.sun_path, path, len);
        sa.sun_path[len] = '\0';
        addr_len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + len + 1);
    }

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    struct timeval tv = { 0, 500 * 1000 };   /* 500 ms hard cap */
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (connect(fd, (struct sockaddr *)&sa, addr_len) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Find "key=value" in a comma-separated key/value list, e.g. the
 * "path=/run/user/1000/bus,guid=..." part of a bus address. */
static const char *sp__address_value(const char *list, size_t list_len,
                                     const char *key, size_t *value_len) {
    size_t key_len = strlen(key);
    size_t pos = 0;
    while (pos < list_len) {
        size_t end = pos;
        while (end < list_len && list[end] != ',')
            end++;
        if (end - pos > key_len && strncmp(list + pos, key, key_len) == 0) {
            *value_len = end - pos - key_len;
            return list + pos + key_len;
        }
        pos = end + 1;
    }
    return NULL;
}

static int sp__dbus_connect(void) {
    const char *env = getenv("DBUS_SESSION_BUS_ADDRESS");

    if (env) {
        /* Use the first "unix:" transport of the address list. */
        size_t pos = 0, total = strlen(env);
        while (pos < total) {
            size_t end = pos;
            while (end < total && env[end] != ';')
                end++;
            if (end - pos > 5 && strncmp(env + pos, "unix:", 5) == 0) {
                size_t vlen = 0;
                const char *v;
                v = sp__address_value(env + pos + 5, end - pos - 5, "path=", &vlen);
                if (v)
                    return sp__dbus_connect_unix(v, vlen, 0);
                v = sp__address_value(env + pos + 5, end - pos - 5, "abstract=", &vlen);
                if (v)
                    return sp__dbus_connect_unix(v, vlen, 1);
                return -1;
            }
            pos = end + 1;
        }
        return -1;
    }

    /* No address exported: try the standard per-user bus location. */
    const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
    if (!runtime_dir)
        return -1;
    char path[128];
    int n = snprintf(path, sizeof(path), "%s/bus", runtime_dir);
    if (n <= 0 || (size_t)n >= sizeof(path))
        return -1;
    return sp__dbus_connect_unix(path, (size_t)n, 0);
}

/* SASL: NUL octet, "AUTH EXTERNAL <hex uid>" -> "OK", then
 * "NEGOTIATE_UNIX_FD" -> "AGREE_UNIX_FD" (or ERROR), then "BEGIN". */
static int sp__dbus_auth(int fd) {
    char uid[24];
    int uid_len = snprintf(uid, sizeof(uid), "%lu", (unsigned long)geteuid());
    if (uid_len <= 0 || (size_t)uid_len >= sizeof(uid))
        return -1;

    char line[128];
    int pos = snprintf(line, sizeof(line), "AUTH EXTERNAL ");
    if (pos < 0 || (size_t)pos >= sizeof(line))
        return -1;
    for (int i = 0; i < uid_len; i++) {
        int n = snprintf(line + pos, sizeof(line) - (size_t)pos,
                         "%02x", (unsigned char)uid[i]);
        if (n != 2)
            return -1;
        pos += n;
    }
    if ((size_t)pos + 3 > sizeof(line))
        return -1;
    line[pos++] = '\r';
    line[pos++] = '\n';
    line[pos] = '\0';

    uint8_t hello[130];
    size_t hello_len = 0;
    hello[hello_len++] = 0;      /* SASL starts with a NUL octet */
    if (hello_len + (size_t)pos > sizeof(hello))
        return -1;
    memcpy(hello + hello_len, line, (size_t)pos);
    hello_len += (size_t)pos;
    if (!sp__dbus_send_all(fd, hello, hello_len))
        return -1;

    char reply[128];
    if (sp__dbus_read_line(fd, reply, sizeof(reply)) != 0)
        return -1;
    if (strncmp(reply, "OK", 2) != 0)
        return -1;

    /* Reference clients negotiate fd passing before BEGIN; the daemon
     * answers AGREE_UNIX_FD or ERROR (unsupported) - both are fine. */
    if (!sp__dbus_send_all(fd, "NEGOTIATE_UNIX_FD\r\n", 19))
        return -1;
    if (sp__dbus_read_line(fd, reply, sizeof(reply)) != 0)
        return -1;

    return sp__dbus_send_all(fd, "BEGIN\r\n", 7) ? 0 : -1;
}

/* Build and send one METHOD_CALL with an optional body of up to two
 * strings. The wire layout: 16-byte fixed header, header-field array,
 * pad to 8, body. "fields" and "body" are built relative to 8-aligned
 * stream positions, so their internal alignment matches the absolute
 * message alignment. */
static int sp__dbus_call(int fd, uint32_t serial, const char *dest,
                         const char *path, const char *iface, const char *member,
                         const char *sig, const char *arg0, const char *arg1) {
    SpDbusBuf body;
    SpDbusBuf fields;
    SpDbusBuf msg;

    memset(&body, 0, sizeof(body));
    memset(&fields, 0, sizeof(fields));
    memset(&msg, 0, sizeof(msg));

    if (arg0) {
        sp__dbuf_pad(&body, 4);   /* u32 length fields are 4-aligned */
        sp__dbuf_string(&body, arg0);
    }
    if (arg1) {
        sp__dbuf_pad(&body, 4);
        sp__dbuf_string(&body, arg1);
    }

    sp__dbus_field_string(&fields, 1, 'o', path);         /* PATH */
    sp__dbus_field_string(&fields, 2, 's', iface);       /* INTERFACE */
    sp__dbus_field_string(&fields, 3, 's', member);      /* MEMBER */
    sp__dbus_field_string(&fields, 6, 's', dest);       /* DESTINATION */
    if (sig)
        sp__dbus_field_signature(&fields, 8, sig);       /* SIGNATURE */

    sp__dbuf_u8(&msg, 'l');       /* little-endian */
    sp__dbuf_u8(&msg, SP_DBUS_METHOD_CALL);
    sp__dbuf_u8(&msg, 0);         /* flags */
    sp__dbuf_u8(&msg, 1);         /* protocol version */
    sp__dbuf_u32(&msg, (uint32_t)body.len);
    sp__dbuf_u32(&msg, serial);
    sp__dbuf_u32(&msg, (uint32_t)fields.len);
    sp__dbuf_put(&msg, fields.buf, fields.len);
    sp__dbuf_pad(&msg, 8);
    sp__dbuf_put(&msg, body.buf, body.len);

    if (body.fail || fields.fail || msg.fail)
        return -1;
    return sp__dbus_send_all(fd, msg.buf, msg.len) ? 0 : -1;
}

typedef struct {
    uint8_t type;                /* 2 = method return, 3 = error, 4 = signal */
    uint8_t body[SP_DBUS_MAX];
    size_t body_len;
} SpDbusReply;

static int sp__dbus_read_reply(int fd, SpDbusReply *rep) {
    uint8_t header[16];
    uint32_t fields_len, body_len;
    size_t pad;

    memset(rep, 0, sizeof(*rep));
    if (!sp__dbus_recv_all(fd, header, sizeof(header)))
        return -1;
    if (header[0] != 'l' || header[3] != 1)   /* little-endian, version 1 */
        return -1;
    fields_len = sp__le32(header + 12);
    body_len = sp__le32(header + 4);
    if (fields_len > SP_DBUS_MAX || body_len > SP_DBUS_MAX)
        return -1;
    if (sp__dbus_skip(fd, fields_len) != 0)
        return -1;
    pad = (size_t)((8 - (fields_len & 7)) & 7);  /* body starts 8-aligned */
    if (sp__dbus_skip(fd, pad) != 0)
        return -1;
    if (body_len > 0 && !sp__dbus_recv_all(fd, rep->body, body_len))
        return -1;
    rep->type = header[1];
    rep->body_len = body_len;
    return 0;
}

/* Send one METHOD_CALL and read the reply for it, skipping broadcast
 * signals that may arrive in between. Returns 0 for a method return or
 * error reply (check rep->type), -1 on transport failure. */
static int sp__dbus_roundtrip(int fd, uint32_t serial, const char *dest,
                               const char *path, const char *iface, const char *member,
                               const char *sig, const char *arg0, const char *arg1,
                               SpDbusReply *rep) {
    if (sp__dbus_call(fd, serial, dest, path, iface, member, sig, arg0, arg1) != 0)
        return -1;
    for (int i = 0; i < 4; i++) {
        if (sp__dbus_read_reply(fd, rep) != 0)
            return -1;
        if (rep->type == SP_DBUS_SIGNAL)
            continue;            /* broadcast signal: not ours */
        return 0;               /* method return or error */
    }
    return -1;                  /* nothing but signals: give up */
}

/* org.freedesktop.portal.Settings.Read("org.freedesktop.appearance",
 * "color-scheme") -> v(u). 0 = no preference, 1 = dark, 2 = light. */
static int sp__portal_color_scheme(uint32_t *scheme_out) {
    int fd = sp__dbus_connect();
    if (fd < 0)
        return -1;

    SpDbusReply rep;
    int result = -1;
    memset(&rep, 0, sizeof(rep));

    /* The reference daemon refuses messages from a connection that has
     * not said Hello yet, so Hello first, then the portal Read. */
    if (sp__dbus_auth(fd) == 0 &&
        sp__dbus_roundtrip(fd, 1, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                           "org.freedesktop.DBus", "Hello", NULL, NULL, NULL,
                           &rep) == 0 &&
        rep.type == SP_DBUS_METHOD_RETURN &&
        sp__dbus_roundtrip(fd, 2, "org.freedesktop.portal.Desktop",
                           "/org/freedesktop/portal/desktop",
                           "org.freedesktop.portal.Settings", "Read", "ss",
                           "org.freedesktop.appearance", "color-scheme",
                           &rep) == 0 &&
        rep.type == SP_DBUS_METHOD_RETURN &&
        rep.body_len >= 8 && rep.body[0] == 1 && rep.body[1] == 'u') {
        /* Reply body: variant with signature "u", 4-byte aligned. */
        *scheme_out = sp__le32(rep.body + 4);
        result = 0;
    }
    close(fd);
    return result;
}

static bool sp__portal_prefers_dark(void) {
    uint32_t scheme = 0;
    if (sp__portal_color_scheme(&scheme) != 0)
        return true;             /* unreadable: fall back to dark */
    return scheme == 1;
}
#endif /* !(_WIN32 || __APPLE__) */

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */

bool sp_system_prefers_dark(void) {
#if defined(_WIN32)
    return sp__win32_prefers_dark();
#elif defined(__APPLE__)
    return sp__macos_prefers_dark();
#else
    return sp__portal_prefers_dark();
#endif
}

SpTheme sp_theme_from_system(void) {
    return sp_system_prefers_dark() ? sp_theme_dark() : sp_theme_light();
}
