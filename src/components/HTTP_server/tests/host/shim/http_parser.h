/* Host shim of http_parser.h: the method numbers the handlers name. */
#ifndef SHIM_HTTP_PARSER_H
#define SHIM_HTTP_PARSER_H

enum http_method { HTTP_DELETE = 0, HTTP_GET = 1, HTTP_POST = 3, HTTP_PUT = 4, HTTP_PATCH = 28, HTTP_OPTIONS = 6, HTTP_ANY = 99 };

#endif
