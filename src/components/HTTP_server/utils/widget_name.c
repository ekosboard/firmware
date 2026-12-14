#include "widget_name.h"

#include <stddef.h>

bool widget_template_name_is_valid(const char *name)
{
    if (name == NULL)
        return false;

    size_t len = 0;
    for (; name[len] != '\0'; len++)
    {
        if (len >= WIDGET_TEMPLATE_NAME_MAX_LEN)
            return false;

        char c = name[len];
        bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (plain)
            continue;
        /* a '.' between two plain characters */
        if (c == '.' && len > 0 && name[len - 1] != '.' && name[len + 1] != '\0' && name[len + 1] != '.')
            continue;
        return false;
    }
    return len > 0;
}
