/*
 * api.h - JSON API routing for products, orders and health checks.
 */
#ifndef CAFFEINE_API_H
#define CAFFEINE_API_H

#include <stddef.h>

#include "json.h"
#include "server.h"

/*
 * Try to handle a request as an API route.
 *
 * Returns 1 when the path belongs to /api (the response is then written into
 * body/status/content_type/extra_headers), or 0 when the request is not an
 * API request and should be served as a static file.
 *
 * extra_headers holds additional header lines (for example "Allow: GET\r\n")
 * or an empty string.
 */
int api_handle(const HttpRequest *req, StrBuf *body, int *status,
               char *content_type, size_t content_type_size,
               char *extra_headers, size_t extra_headers_size);

#endif /* CAFFEINE_API_H */
