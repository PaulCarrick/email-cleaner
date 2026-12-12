#include <cstdlib>
#include <filesystem>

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
  const auto permissions = std::filesystem::status(path).permissions();
  EXPECT_EQ(permissions & (std::filesystem::perms::group_all | std::filesystem::perms::others_all),
            std::filesystem::perms::none);
}

TEST_F(SecretStoreTests, RemembersKeychainMigration) {
  EXPECT_FALSE(email_cleaner::secretsMigratedFromKeychain());
  email_cleaner::markSecretsMigratedFromKeychain();
  EXPECT_TRUE(email_cleaner::secretsMigratedFromKeychain());
}
