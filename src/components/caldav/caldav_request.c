/* What a CalDAV widget sends: the body of the time-range query and the Basic header. See caldav.h. No ESP-IDF call. */

#include "caldav.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

int caldav_report_body(char *out, size_t size, int64_t start, int64_t end)
{
    if (out == NULL || size == 0 || start < 0 || end <= start)
        return -1;
    const time_t s = (time_t)start, e = (time_t)end;
    struct tm ts, te;
    if (gmtime_r(&s, &ts) == NULL || gmtime_r(&e, &te) == NULL)
        return -1;
    char a[17], b[17];
    if (strftime(a, sizeof(a), "%Y%m%dT%H%M%SZ", &ts) != 16 || strftime(b, sizeof(b), "%Y%m%dT%H%M%SZ", &te) != 16)
        return -1;

    /* the same request the widget always sent: the properties are the entity tag and the calendar object */
    const int n = snprintf(out, size,
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<c:calendar-query xmlns:d=\"DAV:\" xmlns:c=\"urn:ietf:params:xml:ns:caldav\">"
            "<d:prop><d:getetag/><c:calendar-data/></d:prop>"
            "<c:filter>"
            "<c:comp-filter name=\"VCALENDAR\">"
            "<c:comp-filter name=\"VEVENT\">"
            "<c:time-range start=\"%s\" end=\"%s\"/>"
            "</c:comp-filter>"
            "</c:comp-filter>"
            "</c:filter>"
            "</c:calendar-query>",
            a, b);
    return (n < 0 || (size_t)n >= size) ? -1 : n;
}

/* byte i of "user:password", without ever holding that text */
static unsigned char cred_at(const char *user, size_t ul, const char *pw, size_t i)
{
    if (i < ul)
        return (unsigned char)user[i];
    if (i == ul)
        return ':';
    return (unsigned char)pw[i - ul - 1];
}

bool caldav_basic_auth(const char *user, const char *password, char *out, size_t size)
{
    static const char tab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (user == NULL || password == NULL || out == NULL || strchr(user, ':') != NULL)
        return false;
    const size_t ul = strlen(user), pl = strlen(password);
    const size_t n = ul + 1 + pl;
    const size_t need = 6 + 4 * ((n + 2) / 3) + 1;
    if (need > size)
        return false;

    memcpy(out, "Basic ", 6);
    char *w = out + 6;
    for (size_t i = 0; i < n; i += 3)
    {
        const unsigned b0 = cred_at(user, ul, password, i);
        const unsigned b1 = i + 1 < n ? cred_at(user, ul, password, i + 1) : 0;
        const unsigned b2 = i + 2 < n ? cred_at(user, ul, password, i + 2) : 0;
        w[0] = tab[b0 >> 2];
        w[1] = tab[((b0 & 3) << 4) | (b1 >> 4)];
        w[2] = i + 1 < n ? tab[((b1 & 15) << 2) | (b2 >> 6)] : '=';
        w[3] = i + 2 < n ? tab[b2 & 63] : '=';
        w += 4;
    }
    *w = '\0';
    return true;
}
