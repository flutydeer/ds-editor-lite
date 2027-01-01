#ifndef INFERENCEAUTOMATIONADAPTER_H
#define INFERENCEAUTOMATIONADAPTER_H

#include "InferenceAutomationFacade.h"

#include <optional>

class InferPiece;

namespace Automation {

    [[nodiscard]] std::optional<InferenceStage>
        firstMissingInferenceResult(const InferPiece &piece);
    InferenceRuntimeServices createInferenceAutomationServices();

} // namespace Automation

#endif // INFERENCEAUTOMATIONADAPTER_H
