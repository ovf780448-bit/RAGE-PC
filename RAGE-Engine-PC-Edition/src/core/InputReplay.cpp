#include "core/InputReplay.hpp"

namespace rage {

void InputReplay::beginRecording() {
  frames_.clear();
  playbackIndex_ = 0;
  recording_ = true;
  playing_ = false;
}

void InputReplay::record(const ReplayFrame& frame) {
  if (recording_) frames_.push_back(frame);
}

void InputReplay::stopRecording() {
  recording_ = false;
}

void InputReplay::beginPlayback() {
  recording_ = false;
  playing_ = !frames_.empty();
  playbackIndex_ = 0;
}

const ReplayFrame* InputReplay::next() {
  if (!playing_ || playbackIndex_ >= frames_.size()) {
    playing_ = false;
    return nullptr;
  }
  return &frames_[playbackIndex_++];
}

void InputReplay::stopPlayback() {
  playing_ = false;
  playbackIndex_ = 0;
}

void InputReplay::clear() {
  frames_.clear();
  playbackIndex_ = 0;
  recording_ = false;
  playing_ = false;
}

} // namespace rage
