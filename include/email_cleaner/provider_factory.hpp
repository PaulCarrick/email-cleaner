#pragma once

#include <memory>

#include "email_cleaner/http_client.hpp"
#include "email_cleaner/mail_provider.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// Creates the provider named in the account's "provider" setting. New vendors are added here.
std::unique_ptr<MailProvider> createMailProvider(const HttpClient& httpClient, const Settings& settings,
                                                 const AccountSettings& account);

}  // namespace email_cleaner
