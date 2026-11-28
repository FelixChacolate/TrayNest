#pragma once

namespace traynest {

enum class IntegrityLevel { Unknown, Low, Medium, High, System };

IntegrityLevel QueryProcessIntegrityLevel();

}  // namespace traynest