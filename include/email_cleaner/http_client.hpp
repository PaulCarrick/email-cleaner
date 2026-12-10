#pragma once

#include <map>
#include <string>

namespace email_cleaner {

struct HttpResponse {
  long statusCode = 0;
  std::string body;
  std::map<std::string, std::string> headers;
};

class HttpClient {
public:
  HttpClient();
  ~HttpClient();
  HttpClient(const HttpClient&) = delete;
  HttpClient& operator=(const HttpClient&) = delete;

  HttpResponse get(const std::string& url, const std::map<std::string, std::string>& headers) const;
  HttpResponse postJson(
    const std::string& url,
    const std::string& jsonBody,
    const std::map<std::string, std::string>& headers) const;
  HttpResponse postForm(const std::string& url, const std::map<std::string, std::string>& formFields) const;

  static std::string urlEncode(const std::string& text);

private:
  HttpResponse perform(
    const std::string& method,
    const std::string& url,
    const std::string& body,
    const std::map<std::string, std::string>& headers) const;
};

}  // namespace email_cleaner
