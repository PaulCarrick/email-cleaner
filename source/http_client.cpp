#include "email_cleaner/http_client.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>

#include <curl/curl.h>

namespace email_cleaner {

namespace {

std::size_t appendBody(char* data, std::size_t size, std::size_t count, void* userData) {
  auto* body = static_cast<std::string*>(userData);
  body->append(data, size * count);
  return size * count;
}

std::size_t storeHeader(char* data, std::size_t size, std::size_t count, void* userData) {
  auto* headers = static_cast<std::map<std::string, std::string>*>(userData);
  const std::string line(data, size * count);
  const auto separator = line.find(':');
  if (separator != std::string::npos) {
    std::string name = line.substr(0, separator);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char character) {
      return static_cast<char>(std::tolower(character));
    });
    std::string value = line.substr(separator + 1);
    const auto first = value.find_first_not_of(" \t");
    const auto last = value.find_last_not_of(" \t\r\n");
    value = first == std::string::npos ? std::string() : value.substr(first, last - first + 1);
    (*headers)[name] = value;
  }
  return size * count;
}

}  // namespace

HttpClient::HttpClient() {
  curl_global_init(CURL_GLOBAL_DEFAULT);
}

HttpClient::~HttpClient() {
  curl_global_cleanup();
}

std::string HttpClient::urlEncode(const std::string& text) {
  std::string encoded;
  static constexpr char hexadecimalDigits[] = "0123456789ABCDEF";
  for (const unsigned char character : text) {
    if (std::isalnum(character) || character == '-' || character == '_' || character == '.' || character == '~') {
      encoded.push_back(static_cast<char>(character));
    } else {
      encoded.push_back('%');
      encoded.push_back(hexadecimalDigits[character >> 4]);
      encoded.push_back(hexadecimalDigits[character & 0x0F]);
    }
  }
  return encoded;
}

HttpResponse HttpClient::get(const std::string& url, const std::map<std::string, std::string>& headers) const {
  return perform("GET", url, {}, headers);
}

HttpResponse HttpClient::postJson(
  const std::string& url,
  const std::string& jsonBody,
  const std::map<std::string, std::string>& headers) const {
  auto allHeaders = headers;
  allHeaders["Content-Type"] = "application/json";
  return perform("POST", url, jsonBody, allHeaders);
}

HttpResponse HttpClient::postForm(const std::string& url, const std::map<std::string, std::string>& formFields) const {
  std::string body;
  for (const auto& [name, value] : formFields) {
    if (!body.empty()) {
      body.push_back('&');
    }
    body += urlEncode(name) + '=' + urlEncode(value);
  }
  return perform("POST", url, body, {{"Content-Type", "application/x-www-form-urlencoded"}});
}

HttpResponse HttpClient::perform(
  const std::string& method,
  const std::string& url,
  const std::string& body,
  const std::map<std::string, std::string>& headers) const {
  CURL* handle = curl_easy_init();
  if (handle == nullptr) {
    throw std::runtime_error("curl_easy_init failed");
  }

  curl_slist* headerList = nullptr;
  for (const auto& [name, value] : headers) {
    headerList = curl_slist_append(headerList, (name + ": " + value).c_str());
  }

  HttpResponse response;
  curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
  curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headerList);
  curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, appendBody);
  curl_easy_setopt(handle, CURLOPT_WRITEDATA, &response.body);
  curl_easy_setopt(handle, CURLOPT_HEADERFUNCTION, storeHeader);
  curl_easy_setopt(handle, CURLOPT_HEADERDATA, &response.headers);
  curl_easy_setopt(handle, CURLOPT_TIMEOUT, 120L);
  curl_easy_setopt(handle, CURLOPT_ACCEPT_ENCODING, "");
  if (method == "POST") {
    curl_easy_setopt(handle, CURLOPT_POST, 1L);
    curl_easy_setopt(handle, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(handle, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
  }

  const CURLcode resultCode = curl_easy_perform(handle);
  if (resultCode == CURLE_OK) {
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &response.statusCode);
  }
  curl_slist_free_all(headerList);
  curl_easy_cleanup(handle);

  if (resultCode != CURLE_OK) {
    throw std::runtime_error(std::string("HTTP request failed: ") + curl_easy_strerror(resultCode));
  }
  return response;
}

}  // namespace email_cleaner
