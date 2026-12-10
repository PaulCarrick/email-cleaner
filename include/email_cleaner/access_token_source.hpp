#pragma once

#include <string>

namespace email_cleaner {

// Supplies OAuth access tokens for one account. Each vendor's sign-in implements this.
class AccessTokenSource {
public:
  virtual ~AccessTokenSource() = default;

  // Returns a valid access token. With forceRefresh, a cached token is not reused.
  virtual std::string accessToken(bool forceRefresh) = 0;
};

}  // namespace email_cleaner
