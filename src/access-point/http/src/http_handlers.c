/**
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * @file http_handlers.c
 *
 * @brief HTTP request handlers for the captive portal.
 *
 * @author Julien F.
 * @date 2026-07-12
 *
 * @details This module implements HTTP request handlers for the captive portal.
 *          It serves the appropriate HTML pages based on the request path.
 */

#include "http_handlers.h"

#include <zephyr/logging/log.h>

#if defined(CONFIG_RELIC_QR_DECODE_SERVER)
#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#endif

#include "http_types.h"
#include "page_captive.h"
#if defined(CONFIG_RELIC_QR_DECODE_SERVER)
#include "qr_decode.h"
#endif
#include "qr_encode.h"
#include "qrcode_to_svg.h"
#include "share_base32.h"
#include "sss.h"
#include "wl_codec.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// ===========================================================================
// Zephyr logging module registration
// ===========================================================================
LOG_MODULE_REGISTER(handlers, LOG_LEVEL_INF);

// ===========================================================================
// Static function declarations
// ===========================================================================

/* Decode one query value, stopping at the next parameter. */
static int url_decode(char *dst, const char *src, size_t dst_size);

/**
 * @brief Encrypt a secret using Shamir's Secret Sharing (SSS).
 *
 * Splits the secret into shares and returns them.
 *
 * @param secret[in] The secret to encrypt (raw bytes).
 * @param secret_len[in] Length of the secret in bytes.
 * @param shares_out[out] Array to hold the generated shares.
 * @param shares_count[out] Number of shares generated.
 *
 * @return 0 on success, negative on error.
 */
static int handler_shamir_split(const uint8_t *secret,
                                size_t secret_len,
                                struct sss_share *shares_out,
                                size_t *shares_count);

/**
 * @brief Parse entry shares from query parameters.
 *
 * Extracts the shares from the query parameters and populates the out_shares array.
 *
 * @param d_dec[in] Comma-separated hex strings of share data.
 * @param x_dec[in] Comma-separated x-coordinates of shares.
 * @param out_shares[out] Array to hold the parsed shares.
 * @param required_shares[in] Number of shares expected.
 *
 * @return 0 on success, negative on error.
 */
static int handler_parse_entry_share(const char *d_dec,
                                     const char *x_dec,
                                     struct sss_share *out_shares,
                                     uint8_t required_shares);

/**
 * @brief Generate a JSON response containing the shares.
 *
 * Formats the shares into a JSON string and returns it.
 *
 * @param shares[in] Array of shares to include in the response.
 *
 * @return Pointer to the complete HTTP response string (static, do not free).
 */
static const char *handler_shares_json_response(const struct sss_share *shares);

static const char *json_string_response(const char *key, const char *value);

/**
 * @brief Parse a hex string (e.g. "5a021ac0") into raw bytes.
 *
 * @param hex[in]    Null-terminated hex string (even length).
 * @param out[out]   Destination buffer (at least len/2 bytes).
 * @param out_max[in] Maximum bytes to write.
 *
 * @return Number of bytes written, or -1 on error.
 */
static int hex_to_bytes(const char *hex, uint8_t *out, size_t out_max);
/**
 * @brief Extract the value of a query parameter from a query string.
 *
 * @param query[in]  The full query string.
 * @param param[in]  Parameter name (without '=').
 * @param out[out]   Buffer for the value.
 * @param out_size[in] Size of the output buffer.
 *
 * @return 0 on success, -1 if not found.
 */
static int get_query_param(const char *query, const char *param, char *out, size_t out_size);

/**
 * @brief Count the number of comma-separated tokens in a string.
 *
 * @param s[in] Comma-separated string.
 *
 * @return Number of tokens (0 if empty or NULL).
 */
static int count_tokens(const char *s);

/**
 * @brief Extract the n-th comma-separated token from a string.
 *
 * @param s[in]     Comma-separated string.
 * @param index[in] 0-based token index.
 * @param out[out]  Buffer for the token.
 * @param out_size[in] Size of the output buffer.
 *
 * @return 0 on success, -1 if not found.
 */
static int get_token(const char *s, int index, char *out, size_t out_size);

/**
 * @brief Render a text payload as a QR code SVG HTTP response.
 *
 * @param text[in] Text to encode (NUL-terminated, must not be NULL).
 *
 * @return Complete HTTP response string (static, do not free).
 */
static const char *handler_qr_svg_render(const char *text);

// ===========================================================================
// Public functions definition
// ===========================================================================
const char *handler_root(const struct http_request *req)
{
    (void)req;
    return PAGE_CAPTIVE;
}

const char *handler_split(const struct http_request *req)
{
    (void)req;
    return PAGE_SPLIT;
}

const char *handler_unsplit(const struct http_request *req)
{
    (void)req;
    return PAGE_UNSPLIT;
}

const char *handler_captive_portal(const struct http_request *req)
{
    (void)req;
    /* Any unrecognised request = captive portal page.
     * This covers Android (/generate_204),
     * Apple (/hotspot-detect.html), Windows (/ncsi.txt), etc.
     * Receiving a 200 + HTML instead of the expected
     * response is what triggers the captive portal popup. */
    return PAGE_CAPTIVE;
}

// ===========================================================================
// Public functions
// ===========================================================================
const char *handler_divide(const struct http_request *req)
{
    const char *ret = http_responses_list[HTTP_RESPONSE_BAD_REQUEST];

    if (ret == NULL)
    {
        LOG_ERR("HTTP response for BAD_REQUEST is NULL");
        goto exit;
    }

    const char *query = req->query;
    const char *prefix = "msg=";
    const char *msg_start = strstr(query, prefix);

    if (msg_start)
    {
        msg_start += strlen(prefix);

        if (*msg_start && *msg_start != '&')
        {
            /* Leave room for the terminator in both decompression buffers. */
            char msg_buf[SSS_MAX_SECRET_LEN * 2];
            int decode_status = url_decode(msg_buf, msg_start, sizeof(msg_buf));
            if (decode_status != 0)
            {
                if (decode_status == -ENOSPC)
                {
                    ret = http_responses_list[HTTP_RESPONSE_PAYLOAD_TOO_LARGE];
                }
                goto exit;
            }

            /* Optional BIP-39 compression: compress the seed phrase into a
               compact binary form (2 little-endian bytes per word) before
               splitting, so the shares are smaller. */
            const uint8_t *secret = (const uint8_t *)msg_buf;
            size_t secret_len = strlen(msg_buf);

            uint8_t compressed[SSS_MAX_SECRET_LEN];
            char bip_buf[8];
            if (get_query_param(query, "bip", bip_buf, sizeof(bip_buf)) == 0)
            {
                size_t out_len = 0;
                int rc;

                if (strcmp(bip_buf, BIP_MODE_CLASSIC) == 0)
                {
                    rc = wl_codec_compress(
                        WORD_LIST_BIP39, msg_buf, secret_len, compressed, sizeof(compressed), &out_len);
                }
                else if (strcmp(bip_buf, BIP_MODE_PASSPHRASE) == 0)
                {
                    rc = wl_codec_compress_passphrase(
                        WORD_LIST_BIP39, msg_buf, secret_len, compressed, sizeof(compressed), &out_len);
                }
                else
                {
                    rc = -EINVAL;
                }

                if (rc != 0)
                {
                    LOG_ERR("BIP-39 compression failed");
                    goto exit;
                }
                secret = compressed;
                secret_len = out_len;
                LOG_INF("BIP-39 compressed to %zu bytes", secret_len);
            }
            else if (get_query_param(query, "slip", bip_buf, sizeof(bip_buf)) == 0)
            {
                size_t out_len = 0;
                int rc;

                if (strcmp(bip_buf, SLIP_MODE_CLASSIC) == 0)
                {
                    rc = wl_codec_compress(
                        WORD_LIST_SLIP39, msg_buf, secret_len, compressed, sizeof(compressed), &out_len);
                }
                else if (strcmp(bip_buf, SLIP_MODE_PASSPHRASE) == 0)
                {
                    rc = wl_codec_compress_passphrase(
                        WORD_LIST_SLIP39, msg_buf, secret_len, compressed, sizeof(compressed), &out_len);
                }
                else
                {
                    rc = -EINVAL;
                }

                if (rc != 0)
                {
                    LOG_ERR("SLIP-39 compression failed");
                    goto exit;
                }
                secret = compressed;
                secret_len = out_len;
                LOG_INF("SLIP-39 compressed to %zu bytes", secret_len);
            }

            if (secret_len > SSS_MAX_SECRET_LEN)
            {
                ret = http_responses_list[HTTP_RESPONSE_PAYLOAD_TOO_LARGE];
                goto exit;
            }
            static struct sss_share shares[SSS_N];
            size_t shares_count = 0;
            if (handler_shamir_split(secret, secret_len, shares, &shares_count) < 0)
            {
                LOG_ERR("Failed to encrypt secret");
                goto exit;
            }

            ret = handler_shares_json_response(shares);
        }
        else
        {
            LOG_ERR("Empty 'msg' parameter");
        }
    }
    else
    {
        LOG_ERR("Missing 'msg' parameter");
    }

exit:
    return (ret);
}

const char *handler_reconstruct(const struct http_request *req)
{
    const char *ret = http_responses_list[HTTP_RESPONSE_BAD_REQUEST];
    const char *query = req->query;
    static char d_buf[2048];
    static char x_buf[64];
    d_buf[0] = '\0';
    x_buf[0] = '\0';

    if (get_query_param(query, "d", d_buf, sizeof(d_buf)) != 0 ||
        get_query_param(query, "x", x_buf, sizeof(x_buf)) != 0)
    {
        goto exit;
    }

    /* URL-decode in case the client sent %2C etc. */
    static char d_dec[2048];
    static char x_dec[64];
    if (url_decode(d_dec, d_buf, sizeof(d_dec)) || url_decode(x_dec, x_buf, sizeof(x_dec)))
    {
        goto exit;
    }

    // Count and check the number of shares provided and validate
    int count = count_tokens(d_dec);
    if (count < 2 || count != count_tokens(x_dec))
    {
        goto exit;
    }

    if (count > SSS_N)
    {
        goto exit;
    }

    static struct sss_share shares[SSS_N];

    // Parse entry shares from query parameters (get the shares and their x-coordinates)
    if (handler_parse_entry_share(d_dec, x_dec, shares, count) != 0)
    {
        goto exit;
    }

    /* Reconstruct the secret */
    static uint8_t secret[SSS_MAX_SECRET_LEN + 1];

    if (sss_combine(shares, (unsigned int)count, secret, shares[0].len) != 0)
    {
        ret = http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
        goto exit;
    }

    /* Build JSON response */
    secret[shares[0].len] = '\0';
    const char *secret_text = (const char *)secret;

    /* Optional BIP-39 decompression: the reconstructed secret is a compact
       binary form of a seed phrase (and optionally a passphrase); expand it
       back to the text form. */
    char bip_buf[8];
    if (get_query_param(query, "bip", bip_buf, sizeof(bip_buf)) == 0)
    {
        static char decompressed[SSS_MAX_SECRET_LEN * 2];
        size_t out_len = 0;
        int rc;

        if (strcmp(bip_buf, BIP_MODE_CLASSIC) == 0)
        {
            rc = wl_codec_decompress(
                WORD_LIST_BIP39, secret, shares[0].len, decompressed, sizeof(decompressed), &out_len);
        }
        else if (strcmp(bip_buf, BIP_MODE_PASSPHRASE) == 0)
        {
            rc = wl_codec_decompress_passphrase(
                WORD_LIST_BIP39, secret, shares[0].len, decompressed, sizeof(decompressed), &out_len);
        }
        else
        {
            rc = -EINVAL;
        }

        if (rc != 0)
        {
            LOG_ERR("BIP-39 decompression failed");
            ret = http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
            goto exit;
        }
        secret_text = decompressed;
        LOG_INF("BIP-39 decompressed to %zu bytes", out_len);
    }
    else if (get_query_param(query, "slip", bip_buf, sizeof(bip_buf)) == 0)
    {
        static char decompressed[SSS_MAX_SECRET_LEN * 2];
        size_t out_len = 0;
        int rc;

        if (strcmp(bip_buf, SLIP_MODE_CLASSIC) == 0)
        {
            rc = wl_codec_decompress(
                WORD_LIST_SLIP39, secret, shares[0].len, decompressed, sizeof(decompressed), &out_len);
        }
        else if (strcmp(bip_buf, SLIP_MODE_PASSPHRASE) == 0)
        {
            rc = wl_codec_decompress_passphrase(
                WORD_LIST_SLIP39, secret, shares[0].len, decompressed, sizeof(decompressed), &out_len);
        }
        else
        {
            rc = -EINVAL;
        }

        if (rc != 0)
        {
            LOG_ERR("SLIP-39 decompression failed");
            ret = http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
            goto exit;
        }
        secret_text = decompressed;
        LOG_INF("SLIP-39 decompressed to %zu bytes", out_len);
    }

    ret = json_string_response("secret", secret_text);

exit:
    return (ret);
}

const char *handler_qr_svg(const struct http_request *req)
{
    const char *ret = http_responses_list[HTTP_RESPONSE_BAD_REQUEST];
    static char text_buf[1024];

    char raw_text[1024];
    if (get_query_param(req->query, "text", raw_text, sizeof(raw_text)) == 0 &&
        url_decode(text_buf, raw_text, sizeof(text_buf)) == 0)
    {
        ret = handler_qr_svg_render(text_buf);
    }

    return (ret);
}

const char *handler_qr_share_svg(const struct http_request *req)
{
    const char *ret = http_responses_list[HTTP_RESPONSE_BAD_REQUEST];
    static char text_buf[1024];
    static char share_b32[SHARE_B32_BUF_SIZE + 4]; /* "x:" prefix + payload */

    /* Extract "text" query parameter ("x:hex...") */
    char raw_text[1024];
    if (get_query_param(req->query, "text", raw_text, sizeof(raw_text)) != 0 ||
        url_decode(text_buf, raw_text, sizeof(text_buf)) != 0)
    {
        goto exit;
    }

    /* Compress the hex payload to base32 to shrink the QR code. */
    if (share_to_base32(text_buf, share_b32, sizeof(share_b32)) != 0)
    {
        goto exit;
    }

    ret = handler_qr_svg_render(share_b32);

exit:
    return (ret);
}

#if defined(CONFIG_RELIC_QR_DECODE_SERVER)
/* Only inspect complete header lines, never the binary image after the blank line. */
static long qr_content_length(const char *raw)
{
    const char *line = strstr(raw, "\r\n");
    long length = -1;
    while (line != NULL)
    {
        line += 2;
        const char *end = strstr(line, "\r\n");
        if (end == NULL || end == line)
        {
            return end ? length : -1;
        }
        if (strncasecmp(line, "Transfer-Encoding:", 18) == 0)
        {
            return -1;
        }
        if (strncasecmp(line, "Content-Length:", 15) == 0)
        {
            const char *value = line + 15;
            value += strspn(value, " \t");
            if (length >= 0 || !isdigit((unsigned char)*value))
            {
                return -1;
            }
            char *tail;
            errno = 0;
            length = strtol(value, &tail, 10);
            if (errno || tail + strspn(tail, " \t") != end)
            {
                return -1;
            }
        }
        line = end;
    }
    return -1;
}

const char *handler_qr_decode_stream(const struct http_request *req, const char *raw, int client_fd)
{
    uint32_t start = k_uptime_get_32();
    const char *ret = http_responses_list[HTTP_RESPONSE_BAD_REQUEST];
    char w_buf[8];
    char h_buf[8];

    if (strcmp(req->method, "POST") != 0)
    {
        return http_responses_list[HTTP_RESPONSE_METHOD_NOT_ALLOWED];
    }

    /* Image dimensions come from the query string. */
    if (get_query_param(req->query, "w", w_buf, sizeof(w_buf)) != 0 ||
        get_query_param(req->query, "h", h_buf, sizeof(h_buf)) != 0 || w_buf[strspn(w_buf, "0123456789")] ||
        h_buf[strspn(h_buf, "0123456789")])
    {
        LOG_WRN("QR decode: missing or malformed w/h");
        goto exit;
    }

    long w = strtol(w_buf, NULL, 10);
    long h = strtol(h_buf, NULL, 10);
    if (w < 1 || h < 1 || w > QR_DECODE_MAX_DIM || h > QR_DECODE_MAX_DIM)
    {
        LOG_WRN("QR decode: invalid dimensions %ldx%ld (max %d)", w, h, QR_DECODE_MAX_DIM);
        goto exit;
    }

    long content_len = qr_content_length(raw);
    size_t pixels = (size_t)w * (size_t)h;
    if (content_len <= 0 || (size_t)content_len != pixels || req->body_len > pixels)
    {
        if (content_len > (long)pixels || req->body_len > pixels)
        {
            ret = http_responses_list[HTTP_RESPONSE_PAYLOAD_TOO_LARGE];
        }
        LOG_WRN("QR decode: invalid length (%ld bytes for %zu pixels)", content_len, pixels);
        goto exit;
    }

    /* Allocate the decoder context and stream the body straight into its image buffer. */
    struct qr_decode_ctx *ctx = qr_decode_begin((int)w, (int)h, QR_DECODE_BPP_GRAY);
    if (ctx == NULL)
    {
        ret = http_responses_list[HTTP_RESPONSE_SERVICE_UNAVAILABLE];
        LOG_ERR("QR decode: out of memory allocating %lux%lu image", (unsigned long)w, (unsigned long)h);
        goto exit;
    }

    uint8_t *img = qr_decode_buffer(ctx);
    if (img == NULL)
    {
        qr_decode_destroy(ctx);
        ret = http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
        LOG_ERR("QR decode: failed to get image buffer");
        goto exit;
    }

    size_t written = 0;

    /* Body bytes that already arrived with the headers. */
    if (req->body != NULL && req->body_len > 0)
    {
        memcpy(img, req->body, req->body_len);
        written = req->body_len;
    }

    /* Bound the body read: if the upload stalls or the client aborts, return
     * instead of blocking the single-threaded HTTP server forever. Requires
     * CONFIG_NET_CONTEXT_RCVTIMEO=y or SO_RCVTIMEO is silently ignored. */
    struct zsock_timeval tv = {
        .tv_sec = 10,
        .tv_usec = 0,
    };
    if (zsock_setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0)
    {
        qr_decode_destroy(ctx);
        return http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
    }

    /* Read the remainder of the body directly into the image buffer. */
    while (written < (size_t)content_len)
    {
        int n = zsock_recv(client_fd, img + written, (size_t)content_len - written, 0);
        if (n <= 0)
        {
            break;
        }
        written += (size_t)n;
    }

    if (written != pixels)
    {
        LOG_WRN("QR decode: incomplete body (%lu/%ld bytes)", (unsigned long)written, content_len);
        qr_decode_destroy(ctx);
        goto exit;
    }

    /* Finish the decode. */
    static char out[QR_DECODE_MAX_PAYLOAD];
    int grids = 0;
    uint32_t received = k_uptime_get_32();
    int dec = qr_decode_commit(ctx, out, sizeof(out), &grids);
    qr_decode_destroy(ctx);
    LOG_INF("QR %ldx%ld: receive %u ms, decode %u ms, %d grid(s)",
            w,
            h,
            received - start,
            k_uptime_get_32() - received,
            grids);

    if (dec < 0)
    {
        ret = http_responses_list[HTTP_RESPONSE_UNPROCESSABLE_ENTITY];
        goto exit;
    }

    /* The QR payload is a share in "x:base32..." form. Convert it back to
     * "x:hex..." so the front-end keeps consuming hex shares. */
    static char share_hex[QR_DECODE_MAX_PAYLOAD];
    if (share_from_base32(out, (size_t)dec, share_hex, sizeof(share_hex)) != 0)
    {
        ret = http_responses_list[HTTP_RESPONSE_UNSUPPORTED_MEDIA_TYPE];
        LOG_WRN("QR decode: payload is not a base32 share");
        goto exit;
    }

    ret = json_string_response("payload", share_hex);

exit:
    return (ret);
}
#endif /* CONFIG_RELIC_QR_DECODE_SERVER */

// ===========================================================================
// Static functions
// ===========================================================================
static int url_decode(char *dst, const char *src, size_t dst_size)
{
    size_t i = 0;
    while (*src && *src != '&')
    {
        if (i >= dst_size - 1)
        {
            return -ENOSPC;
        }
        if (*src == '%')
        {
            if (!isxdigit((unsigned char)src[1]) || !isxdigit((unsigned char)src[2]) ||
                (src[1] == '0' && src[2] == '0'))
            {
                return -EINVAL;
            }
            char hex[3] = {src[1], src[2], '\0'};
            dst[i++] = (char)strtol(hex, NULL, 16);
            src += 3;
        }
        else if (*src == '+')
        {
            dst[i++] = ' ';
            src++;
        }
        else
        {
            dst[i++] = *src++;
        }
    }
    dst[i] = '\0';
    return 0;
}

static int handler_shamir_split(const uint8_t *secret,
                                size_t secret_len,
                                struct sss_share *shares_out,
                                size_t *shares_count)
{
    int ret = -1; // error by default
    static struct sss_share shares[SSS_N]; // local buffer for shares

    /* --- Shamir's Secret Sharing --- */
    if (secret_len > 0 && secret_len <= SSS_MAX_SECRET_LEN)
    {
        ret = sss_split(secret, secret_len, SSS_N, SSS_K, shares);
        if (ret != 0)
        {
            goto exit; /* error during split */
        }

        memcpy(shares_out, shares, sizeof(shares));
        *shares_count = SSS_N;
        LOG_DBG("SSS split OK — %u shares (threshold %u)", SSS_N, SSS_K);
    }
    else
    {
        LOG_WRN("Secret too long (%zu bytes, max %u)", secret_len, SSS_MAX_SECRET_LEN);
    }

exit:
    return (ret);
}

static int handler_parse_entry_share(const char *d_dec,
                                     const char *x_dec,
                                     struct sss_share *out_shares,
                                     uint8_t required_shares)
{
    int ret = -1; // error by default

    for (int i = 0; i < required_shares; i++)
    {
        static char hex_token[SSS_MAX_SECRET_LEN * 2 + 1];
        static char x_token[8];
        hex_token[0] = '\0';
        x_token[0] = '\0';

        // Parse the i-th share from the comma-separated lists
        if (get_token(d_dec, i, hex_token, sizeof(hex_token)) != 0 ||
            get_token(x_dec, i, x_token, sizeof(x_token)) != 0)
        {
            goto exit;
        }

        /* Parse x value */
        char *endptr;
        long x_val = strtol(x_token, &endptr, 10);
        if (*endptr != '\0' || x_val < 1 || x_val > 255)
        {
            goto exit;
        }

        out_shares[i].x = (uint8_t)x_val;

        /* Parse hex data length (share length = hex chars / 2) */
        size_t hex_len = strlen(hex_token);
        if (hex_len % 2 != 0 || hex_len == 0 || hex_len / 2 > SSS_MAX_SECRET_LEN)
        {
            goto exit;
        }
        out_shares[i].len = hex_len / 2;

        /* Convert hex to bytes */
        if (hex_to_bytes(hex_token, out_shares[i].data, SSS_MAX_SECRET_LEN) < 0)
        {
            goto exit;
        }
    }

    ret = 0; // success
exit:
    return ret;
}

/* HTTP dispatch is single-threaded. Share the response storage across routes. */
static char json_body[SSS_MAX_SECRET_LEN * 2 * 6 + 32]; /* worst case: \u00XX per byte */

static const char *json_response(void)
{
    static char response[4096];
    int n =
        snprintf(response, sizeof(response), http_responses_list[HTTP_RESPONSE_JSON_OK], strlen(json_body), json_body);
    if (n < 0 || (size_t)n >= sizeof(response))
    {
        return http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
    }
    return response;
}

static const char *handler_shares_json_response(const struct sss_share *shares)
{
    char *p = json_body;
    *p++ = '[';
    for (unsigned int i = 0; i < SSS_N; i++)
    {
        static const char digits[] = "0123456789ABCDEF";
        char hex[SSS_MAX_SECRET_LEN * 2 + 1];
        for (size_t j = 0; j < shares[i].len; j++)
        {
            hex[2 * j] = digits[shares[i].data[j] >> 4];
            hex[2 * j + 1] = digits[shares[i].data[j] & 15];
        }
        hex[2 * shares[i].len] = '\0';
        size_t room = sizeof(json_body) - (p - json_body);
        int n = snprintf(p, room, "%s{\"x\":%u,\"d\":\"%s\"}", i ? "," : "", shares[i].x, hex);
        if (n < 0 || (size_t)n + 2 > room)
        {
            return http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
        }
        p += n;
    }
    strcpy(p, "]");
    return json_response();
}

static const char *json_string_response(const char *key, const char *value)
{
    int n = snprintf(json_body, sizeof(json_body), "{\"%s\":\"", key);
    if (n < 0 || (size_t)n + 3 > sizeof(json_body))
    {
        return http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
    }
    char *p = json_body + n;
    while (*value)
    {
        unsigned char c = *value++;
        size_t room = sizeof(json_body) - (p - json_body);
        if (room < 6 + 3) /* longest escape plus closing quote, brace and NUL */
        {
            return http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
        }
        if (c < 0x20)
        {
            if (snprintf(p, room, "\\u%04x", (unsigned)c) != 6)
            {
                return http_responses_list[HTTP_RESPONSE_INTERNAL_SERVER_ERROR];
            }
            p += 6;
        }
        else
        {
            if (c == '"' || c == '\\')
            {
                *p++ = '\\';
            }
            *p++ = (char)c;
        }
    }
    strcpy(p, "\"}");
    return json_response();
}

static int hex_to_bytes(const char *hex, uint8_t *out, size_t out_max)
{
    size_t len = strlen(hex);
    if (len % 2 != 0 || len / 2 > out_max)
    {
        return -1;
    }

    for (size_t i = 0; i < len; i += 2)
    {
        char byte_str[3] = {hex[i], hex[i + 1], '\0'};
        char *endptr;
        long b = strtol(byte_str, &endptr, 16);
        if (*endptr != '\0')
        {
            return -1;
        }
        out[i / 2] = (uint8_t)b;
    }
    return (int)(len / 2);
}

static const char *handler_qr_svg_render(const char *text)
{
    const char *ret = http_responses_list[HTTP_RESPONSE_BAD_REQUEST];
    static char svg_buf[QR_SVG_BUF_SIZE];
    static uint8_t qr_temp[qrcodegen_BUFFER_LEN_MAX];
    static uint8_t qr_code[qrcodegen_BUFFER_LEN_MAX];

    if (text == NULL)
    {
        goto exit;
    }

    /* Generate the QR Code (ECC LOW, mask AUTO, versions 1-40) */
    bool ok = qrcodegen_encodeText(text, qr_temp, qr_code);
    if (!ok)
    {
        ret = http_responses_list[HTTP_RESPONSE_QR_CODE_GENERATION_FAILED];
        goto exit;
    }

    /* Write the HTTP response headers */
    int n = snprintf(svg_buf,
                     sizeof(svg_buf),
                     "HTTP/1.1 200 OK\r\n"
                     "Content-Type: image/svg+xml\r\n"
                     "Connection: close\r\n"
                     "\r\n");
    if (n < 0 || (size_t)n >= sizeof(svg_buf))
    {
        ret = http_responses_list[HTTP_RESPONSE_QR_CODE_GENERATION_FAILED];
        goto exit;
    }

    /* Render the QR code as a pure SVG document, appended after the headers */
    if (qrcode_to_svg(qr_code, qrcodegen_getSize(qr_code), svg_buf + n, sizeof(svg_buf) - n) < 0)
    {
        ret = http_responses_list[HTTP_RESPONSE_QR_CODE_GENERATION_FAILED];
        goto exit;
    }

    ret = svg_buf;

exit:
    return (ret);
}

static int get_query_param(const char *query, const char *param, char *out, size_t out_size)
{
    size_t param_len = strlen(param);
    const char *start = query;

    while (1)
    {
        start = strstr(start, param);
        if (start == NULL)
            return -1;

        /* Check that it's the beginning of a param (at query start or after '&') */
        if (start == query || *(start - 1) == '&')
        {
            if (start[param_len] == '=')
            {
                start += param_len + 1;
                break;
            }
        }
        start += param_len;
    }

    const char *end = start;
    while (*end && *end != '&')
    {
        end++;
    }

    size_t val_len = end - start;
    if (val_len >= out_size)
    {
        return -1;
    }

    memcpy(out, start, val_len);
    out[val_len] = '\0';

    return 0;
}

static int count_tokens(const char *s)
{
    if (s == NULL || *s == '\0')
        return 0;
    int n = 1;
    while (*s)
    {
        if (*s == ',')
            n++;
        s++;
    }
    return n;
}

static int get_token(const char *s, int index, char *out, size_t out_size)
{
    int current = 0;
    const char *start = s;

    while (1)
    {
        if (current == index)
        {
            const char *end = start;
            while (*end && *end != ',')
            {
                end++;
            }
            size_t len = end - start;
            if (len >= out_size)
            {
                return -1;
            }
            memcpy(out, start, len);
            out[len] = '\0';
            return 0;
        }

        while (*start && *start != ',')
        {
            start++;
        }
        if (*start == '\0')
        {
            return -1; /* not enough tokens */
        }
        start++; /* skip ',' */
        current++;
    }
}
