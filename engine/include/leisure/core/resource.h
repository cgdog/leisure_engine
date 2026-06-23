#pragma once

#include <string>

namespace leisure {

/**
 * @brief Base class for all loadable resources.
 */
class Resource {
public:
    virtual ~Resource() = default;

    const std::string& GetPath() const { return path_; }
    bool IsLoaded() const { return loaded_; }

protected:
    std::string path_;
    bool loaded_ = false;
};

} // namespace leisure
