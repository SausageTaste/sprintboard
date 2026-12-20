#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <absl/strings/str_split.h>
#include <absl/strings/strip.h>


namespace sung::detail {

    class ImageQuery {

    public:
        explicit ImageQuery(const std::string& query) {
            for (auto part : absl::StrSplit(query, ',')) {
                part = absl::StripAsciiWhitespace(part);
                if (part.empty())
                    continue;

                const auto excluded = part.starts_with('-');
                if (excluded) {
                    part.remove_prefix(1);
                    part = absl::StripAsciiWhitespace(part);
                    if (part.empty())
                        continue;
                }

                if (!excluded && part.starts_with("model:")) {
                    model_ = std::string{ part.substr(6) };
                } else if (!excluded && part.starts_with("dim:")) {
                    const auto dim = part.substr(4);
                    if (dim == "ver") {
                        shape_ = Shape::vertical;
                    } else if (dim == "hor") {
                        shape_ = Shape::horizontal;
                    } else if (dim == "sqr") {
                        shape_ = Shape::square;
                    }
                } else if (excluded) {
                    excluded_terms_.emplace_back(part);
                } else {
                    included_terms_.emplace_back(part);
                }
            }
        }

        bool matches_dimensions(const int width, const int height) const {
            switch (shape_) {
                case Shape::vertical:
                    return height > width;
                case Shape::horizontal:
                    return width > height;
                case Shape::square:
                    return width == height;
                case Shape::any:
                    break;
            }
            return true;
        }

        bool needs_metadata() const {
            return !model_.empty() || !included_terms_.empty() ||
                   !excluded_terms_.empty();
        }

        bool matches_without_metadata() const {
            return model_.empty() && included_terms_.empty();
        }

        bool matches_metadata(
            const std::string& model,
            const std::vector<std::string>& prompts,
            const std::vector<std::string>& tags = {}
        ) const {
            if (!model_.empty() && !model.contains(model_))
                return false;

            const auto contains_term = [&](const std::string& term) {
                for (const auto& prompt : prompts) {
                    if (prompt.contains(term))
                        return true;
                }
                for (const auto& tag : tags) {
                    if (tag.contains(term))
                        return true;
                }
                return false;
            };

            for (const auto& term : excluded_terms_) {
                if (contains_term(term))
                    return false;
            }

            for (const auto& term : included_terms_) {
                if (!contains_term(term))
                    return false;
            }

            return true;
        }

    private:
        enum class Shape { any, vertical, horizontal, square };

        std::vector<std::string> included_terms_;
        std::vector<std::string> excluded_terms_;
        std::string model_;
        Shape shape_ = Shape::any;
    };

}  // namespace sung::detail
