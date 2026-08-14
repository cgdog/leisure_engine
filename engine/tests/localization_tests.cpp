#include <leisure/core/localization.h>

#include <filesystem>
#include <fstream>
#include <string>

#include <gtest/gtest.h>

namespace leisure {
namespace {

class LocalizationTests : public ::testing::Test {
protected:
    void SetUp() override {
        directory_ = std::filesystem::temp_directory_path() /
            "leisure_localization_tests";
        std::filesystem::create_directories(directory_);
        path_ = directory_ / "catalog.json";
    }

    void TearDown() override {
        std::error_code error;
        std::filesystem::remove_all(directory_, error);
    }

    void Write(std::string_view json) const {
        std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
        stream << json;
    }

    std::filesystem::path directory_;
    std::filesystem::path path_;
};

TEST_F(LocalizationTests, LoadsLanguagesFallbackAndFormattingFromCatalog) {
    Write(R"json({
        "format_version": 1,
        "default_language": "zh-Hans",
        "fallback_language": "en",
        "languages": [
            {
                "id": "zh-Hans",
                "display_name": "简体中文",
                "translations": {
                    "greeting": "你好，{0}！",
                    "braces": "{{{0}}}"
                }
            },
            {
                "id": "en",
                "display_name": "English",
                "translations": {
                    "greeting": "Hello, {0}!",
                    "fallback_only": "Fallback"
                }
            }
        ]
    })json");

    Localization localization;
    std::string error;
    ASSERT_TRUE(localization.LoadCatalog(path_, &error)) << error;
    EXPECT_EQ(localization.GetLanguage(), "zh-Hans");
    EXPECT_EQ(localization.GetFallbackLanguage(), "en");
    ASSERT_EQ(localization.GetLanguages().size(), 2u);
    EXPECT_EQ(localization.GetLanguages()[0].display_name, "简体中文");
    EXPECT_EQ(localization.Format("greeting", {"水族馆"}),
              "你好，水族馆！");
    EXPECT_EQ(localization.Format("braces", {"value"}), "{value}");
    EXPECT_EQ(localization.Translate("fallback_only"), "Fallback");

    localization.SetLanguage("en");
    EXPECT_EQ(localization.Format("greeting", {"Aquarium"}),
              "Hello, Aquarium!");
}

TEST_F(LocalizationTests, RejectsInvalidCatalogWithoutMutatingExistingText) {
    Localization localization;
    localization.AddTranslation("en", "existing", "Existing");
    Write(R"json({
        "format_version": 1,
        "default_language": "en",
        "fallback_language": "en",
        "languages": [{
            "id": "en",
            "display_name": "English",
            "translations": {"invalid": 42}
        }]
    })json");

    std::string error;
    EXPECT_FALSE(localization.LoadCatalog(path_, &error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(localization.Translate("existing"), "Existing");
    EXPECT_TRUE(localization.GetLanguages().empty());
}

TEST_F(LocalizationTests, RejectsMalformedJsonWithoutThrowing) {
    Write("{ not valid json");

    Localization localization;
    std::string error;
    EXPECT_FALSE(localization.LoadCatalog(path_, &error));
    EXPECT_NE(error.find("Failed to parse localization catalog"),
              std::string::npos);
}

}  // namespace
}  // namespace leisure
