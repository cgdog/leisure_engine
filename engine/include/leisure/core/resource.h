#pragma once

#include <string>

namespace leisure {

/**
 * @brief Base class for all loadable resources.
 */
class Resource {
public:
    /** Allows destruction through a Resource pointer. */
    virtual ~Resource() = default;

    /** Returns the normalized source path associated with this resource. */
    const std::string& GetPath() const { return path_; }
    /** Returns whether resource loading completed successfully. */
    bool IsLoaded() const { return loaded_; }

protected:
    std::string path_;
    bool loaded_ = false;
};

} // namespace leisure
