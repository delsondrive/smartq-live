#include "app/AudioHost.h"

#include <algorithm>
#include <cmath>
#include <thread>
#include <utility>

#include "app/WallClock.h"

namespace sqlive::app {

namespace {

constexpr int kRetryMs = 2000;
constexpr double kToneHz = 440.0;
constexpr float kToneGain = 0.1f;                                // -20 dB
constexpr int kAllOutputs = 256;                                 // asked for; a device opens the ones it has

// This computer's binding in the rig when it names an interface; nullptr otherwise.
const model::ComputerBinding* bindingForThisComputer(const Session& session) {
    const auto* here = session.thisComputer();
    return here != nullptr && here->deviceName.isNotEmpty() ? here : nullptr;
}

}  // namespace

AudioHost::AudioHost(Session& session) : session_(session), engine_(session.engine()) {
    out_ptrs_.resize((std::size_t) kAllOutputs);
    session_.attachAudioHost(this);
    session_.changes().addChangeListener(this);                  // the rig's mic inputs are followed (followRigInputs)
    manager_.addAudioCallback(this);                             // no device is open yet, so nothing starts here
}

AudioHost::~AudioHost() {
    session_.changes().removeChangeListener(this);
    stopTimer();
    const bool playing = engine_.status().playingSerial != 0;
    changing_ = true;
    manager_.removeAudioCallback(this);
    manager_.closeAudioDevice();
    if (playing) engine_.deviceStopped();                        // see close()
    alive_.reset();                                              // calls already posted do nothing now
    if (running_) session_.setDeviceRunning(false);
    session_.attachAudioHost(nullptr);
}

// ---- Choosing and opening ----------------------------------------------------------------------------------------------

juce::StringArray AudioHost::deviceTypes() {
    juce::StringArray names;
    for (const auto* type : manager_.getAvailableDeviceTypes()) names.add(type->getTypeName());
    return names;
}

juce::StringArray AudioHost::devicesOfType(const juce::String& type) {
    auto* found = findType(type);
    if (found == nullptr) return {};
    found->scanForDevices();                                     // one plugged in since the last look is listed too
    return found->getDeviceNames(false);
}

juce::AudioIODeviceType* AudioHost::findType(const juce::String& type) {
    for (auto* candidate : manager_.getAvailableDeviceTypes())
        if (candidate->getTypeName() == type) return candidate;
    return nullptr;
}

juce::Result AudioHost::open(const DeviceChoice& choice) {
    auto* type = findType(choice.type);
    if (type == nullptr) {
        if (!running_) session_.setDeviceRunning(false);
        return juce::Result::fail("This computer has no " + choice.type + " devices.");
    }
    const bool wasRunning = running_;
    const bool playing = engine_.status().playingSerial != 0;    // the old device closes under a song that may be playing
    if (running_) session_.audioInterrupted();                   // the old device stops now
    running_ = false;
    closeDevice();
    type->scanForDevices();                                      // an interface plugged in again is found

    // Through the settings form, so the manager opens exactly this type and device and never a default one on the way.
    juce::BigInteger outputs;
    outputs.setRange(0, kAllOutputs, true);
    // Inputs only through ASIO, which opens them with the outputs as one device at a small buffer; none for a rig without
    // mics, so it opens exactly as before.
    const int inputs = choice.type == "ASIO" ? std::clamp(choice.inputChannels, 0, kAllOutputs) : 0;
    juce::BigInteger inputBits;
    if (inputs > 0) inputBits.setRange(0, inputs, true);
    juce::XmlElement setup("DEVICESETUP");
    setup.setAttribute("deviceType", choice.type);
    setup.setAttribute("audioOutputDeviceName", choice.name);
    setup.setAttribute("audioInputDeviceName", inputs > 0 ? choice.name : juce::String());
    setup.setAttribute("audioDeviceRate", choice.sampleRate);
    setup.setAttribute("audioDeviceBufferSize", choice.bufferSize);
    setup.setAttribute("audioDeviceInChans", inputs > 0 ? inputBits.toString(2) : juce::String("0"));
    setup.setAttribute("audioDeviceOutChans", outputs.toString(2));
    changing_ = true;                                            // its start prepares the engine; this takes it from there
    const auto error = manager_.initialise(inputs, kAllOutputs, &setup, false);
    changing_ = false;

    auto* device = manager_.getCurrentAudioDevice();
    if (error.isNotEmpty() || device == nullptr || device->getTypeName() != choice.type) {
        closeDevice();
        // The old device was closed under a song that may have been playing and no new one started to prepare the engine:
        // its MIDI is ended here, as close() does, so no note is left sounding and the gear following start and stop stops.
        if (playing) engine_.deviceStopped();
        session_.setDeviceRunning(false);
        if (wasRunning && onChanged) onChanged();
        return juce::Result::fail("Can't open " + choice.name + "." + (error.isNotEmpty() ? " " + error : juce::String()));
    }
    deviceOpened(choice);
    session_.setDeviceRunning(true);
    deviceBack(device->getCurrentSampleRate(), device->getActiveOutputChannels().countNumberOfSetBits());
    return juce::Result::ok();
}

juce::Result AudioHost::openFromRig() {
    const auto* binding = bindingForThisComputer(session_);
    if (binding == nullptr) {
        stopTimer();                                             // nothing keeps looking for a device the rig no longer names
        last_choice_.reset();
        if (!running_) session_.setDeviceRunning(false);
        return juce::Result::fail("This rig hasn't been set up on this computer yet.");
    }
    const auto choice = choiceFor(*session_.model().rig(session_.rigId()), *binding);
    auto opened = open(choice);
    if (opened.failed()) {
        // The rig's own interface isn't there (unplugged when the app started, after a restart mid-show): taken as lost, and
        // tried again every 2 s like one that went away, so it is found once it is plugged in, stopped and silent.
        last_choice_ = choice;
        if (!lost_) deviceLost();
        else if (!isTimerRunning()) startTimer(kRetryMs);
    }
    return opened;
}

bool AudioHost::isRetrying() const { return isTimerRunning(); }

bool AudioHost::hasBindingForThisComputer() const { return bindingForThisComputer(session_) != nullptr; }

DeviceChoice AudioHost::choiceFor(const model::RigDoc& rig, const model::ComputerBinding& binding) {
    DeviceChoice choice{binding.deviceType, binding.deviceName, rig.sampleRate, rig.bufferSize};
    if (binding.deviceType == "ASIO")
        for (const auto& input : rig.inputs) choice.inputChannels = std::max(choice.inputChannels, input.channel);
    return choice;
}

void AudioHost::close() {
    stopTimer();
    const bool had = running_ || lost_;
    const bool playing = engine_.status().playingSerial != 0;
    if (running_) session_.audioInterrupted();
    running_ = false;
    lost_ = false;
    closeDevice();
    // Closed on purpose, it skipped deviceStopping (changing_ was set): the MIDI is ended here, once its callback no longer
    // runs, as a lost device's is, so no note is left sounding and the gear following start and stop stops now.
    if (playing) engine_.deviceStopped();
    session_.setDeviceRunning(false);
    if (had && onChanged) onChanged();
}

void AudioHost::closeDevice() {
    changing_ = true;
    manager_.closeAudioDevice();
    changing_ = false;
}

bool AudioHost::isOpen() const { return running_ && manager_.getCurrentAudioDevice() != nullptr; }
bool AudioHost::isLost() const { return lost_; }

juce::String AudioHost::deviceName() const { return isOpen() ? manager_.getCurrentAudioDevice()->getName() : juce::String(); }
double AudioHost::sampleRate() const { return isOpen() ? manager_.getCurrentAudioDevice()->getCurrentSampleRate() : 0.0; }
int AudioHost::bufferSize() const { return isOpen() ? manager_.getCurrentAudioDevice()->getCurrentBufferSizeSamples() : 0; }

int AudioHost::outputChannels() const {
    return isOpen() ? manager_.getCurrentAudioDevice()->getActiveOutputChannels().countNumberOfSetBits() : 0;
}

int AudioHost::outputLatencySamples() const {
    return isOpen() ? manager_.getCurrentAudioDevice()->getOutputLatencyInSamples() : 0;
}

int AudioHost::inputLatencySamples() const {
    return isOpen() ? manager_.getCurrentAudioDevice()->getInputLatencyInSamples() : 0;
}

int AudioHost::inputChannels() const {
    return isOpen() ? manager_.getCurrentAudioDevice()->getActiveInputChannels().countNumberOfSetBits() : 0;
}

int AudioHost::deviceInputCount() const {
    if (!isOpen() || manager_.getCurrentAudioDevice()->getTypeName() != "ASIO") return 0;
    return manager_.getCurrentAudioDevice()->getInputChannelNames().size();
}

bool AudioHost::inputsAvailable() const { return isOpen() && manager_.getCurrentAudioDevice()->getTypeName() == "ASIO"; }

double AudioHost::audioLoad() const { return isOpen() ? std::clamp(manager_.getCpuUsage(), 0.0, 1.0) : 0.0; }

int AudioHost::xrunCount() const {
    if (xrunCountForTest) return xrunCountForTest();
    return isOpen() ? manager_.getCurrentAudioDevice()->getXRunCount() : 0;
}

int AudioHost::dropouts() const {
    if (!xrunCountForTest && !isOpen()) return 0;
    const int count = xrunCount();
    return count < 0 ? -1 : std::max(0, count - xrun_base_);
}

void AudioHost::resetDropouts() { xrun_base_ = std::max(0, xrunCount()); }

// ---- Following the rig's mic inputs ------------------------------------------------------------------------------------

void AudioHost::deviceOpened(const DeviceChoice& choice) {
    last_choice_ = choice;
    running_ = true;
}

void AudioHost::changeListenerCallback(juce::ChangeBroadcaster*) {
    const bool show = session_.mode() == Mode::Show;
    if (show && !was_show_) resetDropouts();                      // dropouts are counted since the show started
    was_show_ = show;
    followRigInputs();
}

void AudioHost::followRigInputs() {
    if (!last_choice_.has_value() || session_.mode() == Mode::Show) return;   // a show never reopens its device
    const auto* binding = bindingForThisComputer(session_);
    const auto* rig = session_.model().rig(session_.rigId());
    if (binding == nullptr || rig == nullptr) return;
    const auto wanted = choiceFor(*rig, *binding);
    // Another device is Setup's to open; the same number of inputs needs nothing.
    if (wanted.type != last_choice_->type || !wanted.name.equalsIgnoreCase(last_choice_->name)
        || wanted.inputChannels == last_choice_->inputChannels)
        return;
    if (lost_) {
        last_choice_->inputChannels = wanted.inputChannels;      // the retry opens it with them
        return;
    }
    if (!running_) return;                                       // closed on purpose: nothing opens by itself
    const auto status = engine_.status();
    if (status.state != engine::PlayState::Stopped || status.inGap) return;   // never mid-song: asked again at the stop
    // Nor just after Start: the engine still says Stopped until its next block takes the queued start, but the song is
    // already the session's to play. Asked again at the stop.
    if (session_.now().playing) return;
    if (onReopenForInputs) onReopenForInputs();
    else openFromRig();
}

// ---- The audio thread --------------------------------------------------------------------------------------------------

void AudioHost::setTestTone(int channel) {
    tone_phase_.store(0.0, std::memory_order_relaxed);           // starts at a zero crossing, so it doesn't click on
    tone_channel_.store(std::max(-1, channel), std::memory_order_relaxed);
}

// A sequence lock, as Engine::status: retried until the fields were read between two equal, even counts.
StreamAnchor AudioHost::anchor() const noexcept {
    for (int spins = 0;;) {
        const std::uint32_t before = anchor_seq_.load(std::memory_order_acquire);
        if ((before & 1u) == 0) {
            StreamAnchor a;
            a.valid = anchor_valid_.load(std::memory_order_relaxed);
            a.streamTime = anchor_stream_time_.load(std::memory_order_relaxed);
            a.wallSeconds = anchor_wall_seconds_.load(std::memory_order_relaxed);
            a.sampleRate = anchor_rate_.load(std::memory_order_relaxed);
            a.outputLatencySeconds = anchor_latency_seconds_.load(std::memory_order_relaxed);
            a.deviceStarts = anchor_device_starts_.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);   // the loads above happen before the count is read again
            if (anchor_seq_.load(std::memory_order_relaxed) == before) return a;
        }
        if (spins < 64) ++spins;
        else std::this_thread::yield();                             // the writer may have been preempted mid-write
    }
}

// The one writer at a time: the audio callback, or deviceStarting while no callback runs. Never waits.
void AudioHost::publishAnchor(bool valid, std::int64_t streamTime, double wallSeconds) noexcept {
    const std::uint32_t seq = anchor_seq_.load(std::memory_order_relaxed);
    anchor_seq_.store(seq + 1, std::memory_order_relaxed);         // odd: writing
    std::atomic_thread_fence(std::memory_order_release);           // a reader that sees any store below sees the odd count
    anchor_valid_.store(valid, std::memory_order_relaxed);
    anchor_stream_time_.store(streamTime, std::memory_order_relaxed);
    anchor_wall_seconds_.store(wallSeconds, std::memory_order_relaxed);
    const double rate = device_rate_.load(std::memory_order_relaxed);
    anchor_rate_.store(rate, std::memory_order_relaxed);
    // The output effects hold every output back (Engine::outputEffectsLatency): MIDI is sent that much later too, so it
    // lands with the audio it goes with.
    const double effects = rate > 0.0 ? engine_.outputEffectsLatency() / rate : 0.0;
    anchor_latency_seconds_.store(device_latency_seconds_.load(std::memory_order_relaxed) + effects, std::memory_order_relaxed);
    anchor_device_starts_.store(device_starts_.load(std::memory_order_relaxed), std::memory_order_relaxed);
    anchor_seq_.store(seq + 2, std::memory_order_release);         // even: done
}

void AudioHost::renderBlock(float* const* out, int numChannels, int frames) noexcept {
    renderBlock(nullptr, 0, out, numChannels, frames);
}

void AudioHost::renderBlock(const float* const* in, int numIn, float* const* out, int numChannels, int frames) noexcept {
    // Before the engine runs: this block's first sample is the engine's stream time now, asked for at this moment.
    publishAnchor(true, engine_.status().streamTime, wallClockSeconds());
    const int inputs = in != nullptr ? std::min(numIn, (int) input_.size()) : 0;
    const int outputs = std::min(numChannels, (int) out_ptrs_.size());
    if (inputs <= 0 || input_frames_ <= 0) {
        engine_.process(out, numChannels, frames);               // no inputs: as it always was
    } else {
        // In pieces the buffer holds (a driver may hand a longer block than it said), each input copied before the engine
        // clears the outputs, which may be the same memory.
        for (int done = 0; done < frames;) {
            const int n = std::min(input_frames_, frames - done);
            for (int c = 0; c < inputs; ++c) {
                auto& copy = input_[(std::size_t) c];
                if (in[c] != nullptr) std::copy(in[c] + done, in[c] + done + n, copy.begin());
                in_ptrs_[(std::size_t) c] = in[c] != nullptr ? copy.data() : nullptr;
            }
            for (int c = 0; c < outputs; ++c) out_ptrs_[(std::size_t) c] = out[c] != nullptr ? out[c] + done : nullptr;
            engine_.process(in_ptrs_.data(), inputs, out_ptrs_.data(), outputs, n);
            done += n;
        }
    }
    const int channel = tone_channel_.load(std::memory_order_relaxed);
    const double rate = engine_.sampleRate();
    if (channel < 0 || channel >= numChannels || out[channel] == nullptr || rate <= 0.0) return;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    const double step = twoPi * kToneHz / rate;
    double phase = tone_phase_.load(std::memory_order_relaxed);
    for (int i = 0; i < frames; ++i) {
        out[channel][i] += kToneGain * (float) std::sin(phase);
        phase += step;
    }
    tone_phase_.store(std::fmod(phase, twoPi), std::memory_order_relaxed);
}

void AudioHost::audioDeviceIOCallbackWithContext(const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                                                 int frames, const juce::AudioIODeviceCallbackContext&) {
    renderBlock(inputs, numInputs, outputs, numOutputs, frames);
}

// ---- The device starting and stopping ----------------------------------------------------------------------------------

void AudioHost::deviceStarting(double sampleRate, int bufferSize, int outputLatencySamples, int inputChannels) {
    engine_.prepare(sampleRate, bufferSize);
    // Room for a block of each input, made here while no callback runs, never on the audio thread.
    const int inputs = std::clamp(inputChannels, 0, engine::kMaxDeviceChannels);
    input_frames_ = inputs > 0 ? std::max(1, bufferSize) : 0;
    input_.assign((std::size_t) inputs, std::vector<float>((std::size_t) input_frames_, 0.0f));
    in_ptrs_.assign((std::size_t) inputs, nullptr);
    // The device's rate and latency, read once here rather than in every block. The last block's anchor was another
    // device's clock, so there is none until this one's first block.
    device_rate_.store(sampleRate, std::memory_order_relaxed);
    device_latency_seconds_.store(sampleRate > 0.0 ? std::max(0, outputLatencySamples) / sampleRate : 0.0,
                                  std::memory_order_relaxed);
    device_starts_.store(device_starts_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    publishAnchor(false, engine_.status().streamTime, 0.0);
}

void AudioHost::audioDeviceAboutToStart(juce::AudioIODevice* device) {
    const double rate = device->getCurrentSampleRate();
    const int channels = device->getActiveOutputChannels().countNumberOfSetBits();
    // Here, before the first callback, while process can't run: the only time the engine may be prepared. So a device that
    // comes back starts stopped and silent, at its own rate. Its latency is read from it here, as outputLatencySamples
    // would say no device is open while open() is still starting it.
    deviceStarting(rate, device->getCurrentBufferSizeSamples(), device->getOutputLatencyInSamples(),
                   device->getActiveInputChannels().countNumberOfSetBits());
    if (changing_) return;                                       // open started it, and takes it from here
    onMessageThread([this, type = device->getTypeName(), name = device->getName(), rate, channels] {
        deviceStarted(type, name, rate, channels);
    });
}

void AudioHost::audioDeviceStopped() {
    if (changing_) return;                                       // open or close stopped it
    deviceStopping();
    onMessageThread([this] { deviceWentAway(); });
}

void AudioHost::audioDeviceError(const juce::String&) {
    if (changing_) return;
    deviceStopping();
    onMessageThread([this] { deviceWentAway(); });
}

// A device that restarts by itself (a rate changed in its own panel) prepares the engine, which stops the song without an
// event, before the posted deviceWentAway runs: the session may see the song gone first, and must take it as cut off.
// The device's callbacks have stopped (the manager holds its callback lock here), so the engine's MIDI is ended now: the
// notes left sounding and the gear following start and stop can't wait for a device that may never come back.
void AudioHost::deviceStopping() {
    engine_.deviceStopped();
    session_.deviceStopping();
}

void AudioHost::onMessageThread(std::function<void()> call) {
    std::weak_ptr<int> alive = alive_;
    juce::MessageManager::callAsync([alive, call = std::move(call)] {
        if (alive.lock() != nullptr) call();
    });
}

void AudioHost::deviceWentAway() {
    if (!running_) return;                                       // already taken as lost, or closed
    // The device is left to the manager: one that restarts by itself (a rate changed in its own panel) comes back through
    // deviceStarted, and the retry's open closes whatever is left before opening it again.
    running_ = false;
    session_.setDeviceRunning(false);
    deviceLost();
}

void AudioHost::deviceStarted(const juce::String& type, const juce::String& name, double sampleRate, int outputChannels) {
    auto* device = manager_.getCurrentAudioDevice();
    if (device == nullptr || device->getTypeName() != type || device->getName() != name) return;   // gone again since
    // The manager falls back to a default device when the open one disappears: never play the show through that.
    if (!last_choice_.has_value() || type != last_choice_->type || !name.equalsIgnoreCase(last_choice_->name)) {
        closeDevice();
        return;
    }
    running_ = true;
    session_.setDeviceRunning(true);
    deviceBack(sampleRate, outputChannels);
}

void AudioHost::deviceLost() {
    lost_ = true;
    session_.audioInterrupted();
    if (onChanged) onChanged();
    if (last_choice_.has_value()) startTimer(kRetryMs);          // only a real open or openFromRig sets it; tests give a type
                                                                 // that doesn't exist, so a retry never opens anything
}

void AudioHost::deviceBack(double sampleRate, int outputChannels) {
    lost_ = false;
    stopTimer();
    xrun_base_ = 0;                                              // a device that opens counts its dropouts from there
    session_.setDevice(sampleRate, outputChannels);
    if (onChanged) onChanged();
}

void AudioHost::timerCallback() {
    if (!lost_ || !last_choice_.has_value()) {
        stopTimer();
        return;
    }
    const auto choice = *last_choice_;
    open(choice);                                                // on success deviceBack stops this timer
}

}  // namespace sqlive::app
