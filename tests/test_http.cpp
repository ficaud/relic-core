// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cstring>
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <unistd.h>

extern "C"
{
#include "http_handlers.h"
#include "qr_decode.h"
}

static std::string get(const std::string &path)
{
    std::string raw = "GET " + path + " HTTP/1.1\r\n\r\n";
    http_request req{};
    if (router_parse(&req, &raw[0], raw.size()) != 0)
    {
        return "parse error";
    }
    return router_dispatch(&req);
}

static void roundTrip(const std::string &encoded, const std::string &expected, const std::string &mode = "")
{
    auto shares = get("/divide?msg=" + encoded + mode);
    ASSERT_EQ(shares.find("HTTP/1.1 200"), 0u);
    std::string data;
    size_t pos = 0;
    for (int i = 0; i < 3; ++i)
    {
        pos = shares.find("\"d\":\"", pos);
        ASSERT_NE(pos, std::string::npos);
        pos += 5;
        data += (i ? "," : "") + shares.substr(pos, shares.find('"', pos) - pos);
    }
    auto response = get("/reconstruct?d=" + data + "&x=1,2,3" + mode);
    std::string body = "{\"secret\":\"" + expected + "\"}";
    ASSERT_EQ(response.find("HTTP/1.1 200"), 0u);
    EXPECT_NE(response.find("Content-Length: " + std::to_string(body.size()) + "\r\n"), std::string::npos);
    EXPECT_EQ(response.substr(response.find("\r\n\r\n") + 4), body);
}

TEST(Http, SecretRoundTrip)
{
    std::string encoded;
    for (int i = 0; i < 256; ++i)
    {
        encoded += "%23";
    }
    roundTrip(encoded, std::string(256, '#'));
    roundTrip("short", "short");
    roundTrip("%22%5C%0A%26%25%C3%A9", "\\\"\\\\\\u000a&%é");
    roundTrip("abandon%3Bpass", "abandon ; pass", "&bip=2");
    roundTrip("academic%3Bpass", "academic ; pass", "&slip=2");
    std::string phrase = "abandon";
    for (int i = 1; i < 24; ++i)
    {
        phrase += "+abandon";
    }
    std::string expanded = phrase;
    std::replace(expanded.begin(), expanded.end(), '+', ' ');
    roundTrip(phrase + "%3B" + std::string(200, 'p'), expanded + " ; " + std::string(200, 'p'), "&bip=2");
}

TEST(Http, RejectsTruncation)
{
    EXPECT_EQ(get("/divide?msg=" + std::string(257, 'x')).find("HTTP/1.1 413"), 0u);
    EXPECT_EQ(get("/divide?msg=" + std::string(513, 'x')).find("HTTP/1.1 413"), 0u);
    EXPECT_EQ(get("/divide?msg=a%00b").find("HTTP/1.1 400"), 0u);
    EXPECT_EQ(get("/divide?msg=a%2").find("HTTP/1.1 400"), 0u);
    EXPECT_EQ(get("/divide?msg=" + std::string(2048, 'x')), "parse error");
}

// Observe whether the handler calls the decoder and releases its image.
struct qr_decode_ctx
{
    uint8_t image[4];
};
static int commits, active;

qr_decode_ctx *qr_decode_begin(int w, int h, int bpp)
{
    if (w != 2 || h != 2 || bpp != 1)
    {
        return nullptr;
    }
    ++active;
    return new qr_decode_ctx;
}

uint8_t *qr_decode_buffer(qr_decode_ctx *ctx)
{
    return ctx->image;
}

int qr_decode_commit(qr_decode_ctx *ctx, char *, size_t, int *)
{
    ++commits;
    EXPECT_EQ(memcmp(ctx->image, "abcd", 4), 0);
    return -1;
}

void qr_decode_destroy(qr_decode_ctx *ctx)
{
    --active;
    delete ctx;
}

static void upload(const std::string &header, const std::string &tail, int status, int expectedCommits)
{
    std::string raw = "POST /qr_decode?w=2&h=2 HTTP/1.1\r\n" + header + "\r\n\r\nab";
    http_request req{};
    ASSERT_EQ(router_parse(&req, &raw[0], raw.size()), 0);
    int fd[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fd), 0);
    ASSERT_EQ(write(fd[1], tail.data(), tail.size()), (ssize_t)tail.size());
    close(fd[1]);
    commits = 0;
    std::string response = handler_qr_decode_stream(&req, raw.c_str(), fd[0]);
    close(fd[0]);
    EXPECT_EQ(response.find("HTTP/1.1 " + std::to_string(status)), 0u);
    EXPECT_EQ(commits, expectedCommits);
    EXPECT_EQ(active, 0);
}

TEST(Http, OnlyDecodesCompleteFrames)
{
    upload("content-length:\t4 ", "cd", 422, 1);
    upload("Content-Length: 4", "c", 400, 0);
    upload("Content-Length: 3", "c", 400, 0);
    upload("Content-Length: 5", "cde", 413, 0);
    upload("Content-Length: 4x", "cd", 400, 0);
    upload("Content-Length: 4\r\nContent-Length: 4", "cd", 400, 0);
    upload("X-Content-Length: 4", "cd", 400, 0);
}
