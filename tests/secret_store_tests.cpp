#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#endif

#include <cstdlib>
#include <filesystem>
#include <string>

#include <gtest/gtest.h>

#include "email_cleaner/platform.hpp"
#include "email_cleaner/secret_store.hpp"

namespace {

class SecretStoreTests : public ::testing::Test {
protected:
  void SetUp() override {
    path = std::filesystem::temp_directory_path() / "email-cleaner-test-secrets" / "secrets.json";
    std::filesystem::remove_all(path.parent_path());
    email_cleaner::setEnvironmentVariable("EMAIL_CLEANER_SECRETS_PATH", path.string());
  }
  void TearDown() override {
    email_cleaner::removeEnvironmentVariable("EMAIL_CLEANER_SECRETS_PATH");
    std::filesystem::remove_all(path.parent_path());
  }
  std::filesystem::path path;
};

}  // namespace

TEST_F(SecretStoreTests, SavesReadsAndRemovesSecrets) {
  EXPECT_EQ(email_cleaner::readSecret("service", "account"), "");
  email_cleaner::writeSecret("service", "account", "p@ss word");
  email_cleaner::writeSecret("service", "other", "second");
  EXPECT_EQ(email_cleaner::readSecret("service", "account"), "p@ss word");
  email_cleaner::deleteSecret("service", "account");
  EXPECT_EQ(email_cleaner::readSecret("service", "account"), "");
  EXPECT_EQ(email_cleaner::readSecret("service", "other"), "second");
}

TEST_F(SecretStoreTests, FileIsReadableOnlyByItsOwner) {
  email_cleaner::writeSecret("service", "account", "secret");
#ifdef _WIN32
  // Windows ignores permission bits; the file's access list must name this user alone and not
  // take entries from its folder.
  PACL accessList = nullptr;
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  ASSERT_EQ(GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr,
                                  &accessList, nullptr, &descriptor),
            ERROR_SUCCESS);
  SECURITY_DESCRIPTOR_CONTROL control = 0;
  DWORD revision = 0;
  GetSecurityDescriptorControl(descriptor, &control, &revision);
  EXPECT_NE(control & SE_DACL_PROTECTED, 0);
  ASSERT_NE(accessList, nullptr);
  ASSERT_EQ(accessList->AceCount, 1);
  ACCESS_ALLOWED_ACE* entry = nullptr;
  ASSERT_TRUE(GetAce(accessList, 0, reinterpret_cast<void**>(&entry)));
  EXPECT_EQ(entry->Header.AceType, ACCESS_ALLOWED_ACE_TYPE);

  HANDLE token = nullptr;
  ASSERT_TRUE(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token));
  DWORD size = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &size);
  std::string buffer(size, '\0');
  ASSERT_TRUE(GetTokenInformation(token, TokenUser, buffer.data(), size, &size));
  CloseHandle(token);
  EXPECT_TRUE(EqualSid(reinterpret_cast<PSID>(&entry->SidStart), reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid));
  LocalFree(descriptor);
#else
  const auto permissions = std::filesystem::status(path).permissions();
  EXPECT_EQ(permissions & (std::filesystem::perms::group_all | std::filesystem::perms::others_all),
            std::filesystem::perms::none);
#endif
}

TEST_F(SecretStoreTests, RemembersKeychainMigration) {
  EXPECT_FALSE(email_cleaner::secretsMigratedFromKeychain());
  email_cleaner::markSecretsMigratedFromKeychain();
  EXPECT_TRUE(email_cleaner::secretsMigratedFromKeychain());
}
