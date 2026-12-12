#include <cstring>
#include <thread>

#include <gtest/gtest.h>

#include "email_cleaner/google_authenticator.hpp"
#include "email_cleaner/socket_support.hpp"

TEST(GoogleAuthenticatorTests, ParsesQueryStrings) {
  const auto parameters = email_cleaner::parseQueryString("code=4%2F0Ab&state=xyz&scope=https%3A%2F%2Fmail.google.com%2F");
  EXPECT_EQ(parameters.at("code"), "4/0Ab");
  EXPECT_EQ(parameters.at("state"), "xyz");
  EXPECT_EQ(parameters.at("scope"), "https://mail.google.com/");
}

TEST(GoogleAuthenticatorTests, LoopbackReceiverIgnoresOtherRequestsAndReturnsRedirect) {
  email_cleaner::LoopbackReceiver receiver;
  const int port = receiver.port();
  std::thread browser([port] {
    for (const char* request : {"GET /favicon.ico HTTP/1.1\r\n\r\n", "GET /?state=s1&code=c1 HTTP/1.1\r\n\r\n"}) {
      const auto client = email_cleaner::openSocket(AF_INET, SOCK_STREAM, 0);
      sockaddr_in address{};
      address.sin_family = AF_INET;
      address.sin_port = htons(static_cast<uint16_t>(port));
      address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      ::connect(client, reinterpret_cast<sockaddr*>(&address), sizeof(address));
      ::send(client, request, static_cast<int>(std::strlen(request)), 0);
      char buffer[256];
      ::recv(client, buffer, static_cast<int>(sizeof(buffer)), 0);
      email_cleaner::closeSocket(client);
    }
  });
  const auto parameters = receiver.waitForRedirect(10);
  browser.join();
  EXPECT_EQ(parameters.at("code"), "c1");
  EXPECT_EQ(parameters.at("state"), "s1");
}
