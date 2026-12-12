#include <gtest/gtest.h>

#include "email_cleaner/body_similarity.hpp"

using email_cleaner::BodySimilarity;

namespace {

const std::string letter =
  "Dear customer, your monthly statement is ready. You can view it online at any time, and we will "
  "keep sending a reminder each month until you choose paperless delivery in your settings page.";

}  // namespace

TEST(BodySimilarityTests, TokenizeBlanksOutLinksAndNumbers) {
  const auto words = BodySimilarity::tokenize("Order 12345 shipped: https://track.example/x See WWW.Shop.com");
  const std::vector<std::string> expected = {"order", "<number>", "shipped:", "<link>", "see", "<link>"};
  EXPECT_EQ(words, expected);
}

TEST(BodySimilarityTests, FindsBodiesThatDifferOnlyInLinksAndNumbers) {
  const auto pairs = BodySimilarity().findSimilarPairs({
    letter + " Account 1111 https://bank.example/a?u=1",
    letter + " Account 2222 https://bank.example/a?u=2",
  });
  ASSERT_EQ(pairs.size(), 1u);
  EXPECT_EQ(pairs.front(), std::make_pair(std::size_t{0}, std::size_t{1}));
}

TEST(BodySimilarityTests, IgnoresUnrelatedAndShortBodies) {
  const auto pairs = BodySimilarity().findSimilarPairs({
    letter,
    "The team picnic is on Saturday at the lake. Bring a dish to share, a chair, and sunscreen; we start at noon.",
    "Thanks!",
    "Thanks!",
  });
  EXPECT_TRUE(pairs.empty());
}
