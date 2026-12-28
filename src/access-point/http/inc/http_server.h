#ifndef ACCESS_POINT_HTTP_SERVER_H
#define ACCESS_POINT_HTTP_SERVER_H

// ===========================================================================
// Definitions
// ===========================================================================
#define HTTP_PORT        (80)
#define HTTP_BACKLOG     (5)
/* Shared stack budget for HTTP and on-device decoding. The XIAO keeps
 * its larger request buffer in static storage and ZXing images in PSRAM. */
#define HTTP_STACK_SIZE  (10240)
#define TLS_STACK_SIZE   (2048)
#define HTTP_PRIORITY    (5)
#define HTTP_RX_BUF_SIZE (2048)

// ===========================================================================
// Public function declaration
// ===========================================================================
/**
 * @brief Start the captive portal HTTP server (dedicated thread, TCP port 80).
 *
 * @return 0 on success, negative error code on failure.
 */
int http_server_start(void);

/**
 * @brief Stop the HTTP server and release resources.
 *
 * @return 0 on success, negative error code on failure.
 */
int http_server_stop(void);

#endif /* ACCESS_POINT_HTTP_SERVER_H */
