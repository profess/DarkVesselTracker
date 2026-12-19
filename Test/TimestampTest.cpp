#include "DataSource/Timestamp.h"

#include <gtest/gtest.h>

TEST(TimestampTest, ParsesEpochAndKnownDates) {
    EXPECT_EQ(timestamp::parseIso8601("1970-01-01T00:00:00"), 0u);
    EXPECT_EQ(timestamp::parseIso8601("2024-12-29T00:00:01"), 1735430401u);
    EXPECT_EQ(timestamp::parseIso8601("2000-02-29T23:59:59"), 951868799u);  // leap day
    EXPECT_EQ(timestamp::parseIso8601("2024-12-29 00:00:01"), 1735430401u); // space separator
}

TEST(TimestampTest, RejectsMalformedInput) {
    EXPECT_FALSE(timestamp::parseIso8601(""));
    EXPECT_FALSE(timestamp::parseIso8601("2024-12-29"));
    EXPECT_FALSE(timestamp::parseIso8601("2024/12/29T00:00:00"));
    EXPECT_FALSE(timestamp::parseIso8601("2024-13-01T00:00:00"));
    EXPECT_FALSE(timestamp::parseIso8601("2024-12-29T25:00:00"));
    EXPECT_FALSE(timestamp::parseIso8601("2024-1a-29T00:00:00"));
}
