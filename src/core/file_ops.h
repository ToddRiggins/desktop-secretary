#pragma once

#include <string>

// Finds a non-colliding destination for source inside folder. Returns the
// original destination when source already lives there. Empty means no name
// could be found.
std::wstring UniqueDestination(const std::wstring& folder, const std::wstring& source);

// Moves source into folder using a unique destination. Returns false when the
// source is missing, the destination cannot be created, or the move fails.
// destination is still the attempted path when the operation fails.
bool MoveFileToFolder(const std::wstring& source, const std::wstring& folder,
                      std::wstring& destination);
