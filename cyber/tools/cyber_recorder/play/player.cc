/******************************************************************************
 * Copyright 2018 The Apollo Authors. All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *****************************************************************************/

#include "cyber/tools/cyber_recorder/play/player.h"

#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include "cyber/init.h"

namespace apollo {
namespace cyber {
namespace record {

const uint64_t Player::kSleepIntervalMiliSec = 100;

Player::Player(const PlayParam& play_param)
    : is_initialized_(false),
      is_stopped_(true),
      consumer_(nullptr),
      producer_(nullptr),
      task_buffer_(nullptr) {
  task_buffer_ = std::make_shared<PlayTaskBuffer>();
  consumer_.reset(new PlayTaskConsumer(task_buffer_, play_param.play_rate));
  producer_.reset(new PlayTaskProducer(task_buffer_, play_param));
}

Player::~Player() { Stop(); }

bool Player::Init() {
  if (is_initialized_.exchange(true)) {
    AERROR << "player has been initialized.";
    return false;
  }

  if (producer_->Init()) {
    consumer_->SetClockWriter(producer_->clock_writer());
    return true;
  }

  is_initialized_.store(false);
  return false;
}

namespace {
class TerminalModeGuard {
 public:
  TerminalModeGuard() {
    if (tcgetattr(STDIN_FILENO, &orig_) == 0) {
      struct termios raw = orig_;
      raw.c_lflag &= ~(ICANON | ECHO);
      raw.c_cc[VMIN] = 0;
      raw.c_cc[VTIME] = 0;
      if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) {
        active_ = true;
      }
    }
  }
  ~TerminalModeGuard() {
    if (active_) {
      tcsetattr(STDIN_FILENO, TCSADRAIN, &orig_);
    }
  }
  bool active() const { return active_; }

 private:
  struct termios orig_{};
  bool active_ = false;
};
}  // namespace

void Player::ThreadFunc_Term() {
  TerminalModeGuard guard;
  if (!guard.active()) {
    return;
  }
  struct pollfd pfd{};
  pfd.fd = STDIN_FILENO;
  pfd.events = POLLIN;
  while (!is_stopped_.load()) {
    const int rc = poll(&pfd, 1, 100);
    if (rc <= 0 || (pfd.revents & POLLIN) == 0) {
      continue;
    }
    char ch = 0;
    if (read(STDIN_FILENO, &ch, 1) != 1) {
      continue;
    }
    switch (ch) {
      case 's':
        is_playonce_ = true;
        break;
      case ' ':
        is_paused_ = !is_paused_;
        break;
      default:
        break;
    }
  }
}

bool Player::Start() {
  if (!is_initialized_.load()) {
    AERROR << "please call Init firstly.";
    return false;
  }

  if (!is_stopped_.exchange(false)) {
    AERROR << "player has been stopped.";
    return false;
  }

  auto& play_param = producer_->play_param();
  std::cout << "\nPlease wait " << play_param.preload_time_s
            << " second(s) for loading...\n"
            << "Hit Ctrl+C to stop, Space to pause, or 's' to step.\n"
            << std::endl;
  producer_->Start();

  auto preload_sec = play_param.preload_time_s;
  while (preload_sec > 0 && !is_stopped_.load() && apollo::cyber::OK()) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    --preload_sec;
  }

  auto delay_sec = play_param.delay_time_s;
  while (delay_sec > 0 && !is_stopped_.load() && apollo::cyber::OK()) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    --delay_sec;
  }

  consumer_->Start(play_param.begin_time_ns);

  std::ios::fmtflags before(std::cout.flags());
  std::cout << std::fixed;
  const double total_progress_time_s =
      static_cast<double>(play_param.end_time_ns - play_param.begin_time_ns) /
          1e9 +
      static_cast<double>(play_param.start_time_s);

  if (isatty(STDIN_FILENO)) {
    term_thread_.reset(new std::thread(&Player::ThreadFunc_Term, this));
  }
  while (!is_stopped_.load() && apollo::cyber::OK()) {
    if (is_playonce_) {
      consumer_->PlayOnce();
      is_playonce_ = false;
    }
    if (is_paused_) {
      consumer_->Pause();
      std::cout << "\r[PAUSED ] Record Time: ";
    } else {
      consumer_->Continue();
      std::cout << "\r[RUNNING] Record Time: ";
    }

    double last_played_msg_real_time_s =
        static_cast<double>(consumer_->last_played_msg_real_time_ns()) / 1e9;

    double progress_time_s =
        static_cast<double>(producer_->play_param().start_time_s);
    if (consumer_->last_played_msg_real_time_ns() > 0) {
      progress_time_s +=
          static_cast<double>(consumer_->last_played_msg_real_time_ns() -
                              consumer_->base_msg_play_time_ns() +
                              consumer_->base_msg_real_time_ns() -
                              producer_->play_param().begin_time_ns) /
          1e9;
    }

    std::cout << std::setprecision(3) << last_played_msg_real_time_s
              << "    Progress: " << progress_time_s << " / "
              << total_progress_time_s;
    std::cout.flush();

    if (producer_->is_stopped() && task_buffer_->Empty()) {
      consumer_->Stop();
      break;
    }
    std::this_thread::sleep_for(
        std::chrono::milliseconds(kSleepIntervalMiliSec));
  }

  std::cout << "\nplay finished." << std::endl;
  std::cout.flags(before);
  return true;
}

bool Player::Stop() {
  if (is_stopped_.exchange(true)) {
    return false;
  }
  producer_->Stop();
  consumer_->Stop();
  if (term_thread_ != nullptr && term_thread_->joinable()) {
    term_thread_->join();
    term_thread_ = nullptr;
  }
  return true;
}

}  // namespace record
}  // namespace cyber
}  // namespace apollo
