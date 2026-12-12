#include <gtest/gtest.h>

#include "email_cleaner/word_similarity.hpp"

TEST(WordSimilarityTests, WordsIgnoreCasePunctuationAndLinks) {
  const auto words = email_cleaner::comparableWords("Hello, World!  Visit https://a.example/?x=1 (now) for $3.50.");
  const std::vector<std::string> expected = {"hello", "world", "visit", "<link>", "now", "for", "3.50"};
  EXPECT_EQ(words, expected);
}

TEST(WordSimilarityTests, IdenticalAndSpacingOnlyDifferencesAre100) {
  EXPECT_EQ(email_cleaner::wordMatchPercent("a b c d", "a  b\n c\td"), 100);
  EXPECT_EQ(email_cleaner::wordMatchPercent("", ""), 100);
}

TEST(WordSimilarityTests, CountsWordsInOrderAgainstTheLongerBody) {
  // 9 of 10 words line up.
  EXPECT_EQ(email_cleaner::wordMatchPercent("one two three four five six seven eight nine ten",
                                            "one two three four five six seven eight nine"),
            90);
  // Order matters: reversed words share only one in order.
  EXPECT_EQ(email_cleaner::wordMatchPercent("a b c d", "d c b a"), 25);
}

TEST(WordSimilarityTests, StopsEarlyBelowTheMinimum) {
  EXPECT_LT(email_cleaner::wordMatchPercent("a b c d e f g h i j", "k l m n o p q r s t", 90), 90);
  EXPECT_EQ(email_cleaner::wordMatchPercent("a b c d e f g h i j", "a b c d e f g h i x", 90), 90);
}
