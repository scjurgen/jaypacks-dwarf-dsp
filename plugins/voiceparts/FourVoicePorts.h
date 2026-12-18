#pragma once

namespace jp
{

/// The per voice port setters that the four voice plugins share, over a VoiceShifterPedal of four voices. The
/// setters of a voice's pitch or interval are the plugin's own.
template <typename Pedal>
class FourVoicePorts : public Pedal
{
  public:
    void setOn1(const float on) noexcept
    {
        this->setVoice(0, on);
    }
    void setDelay1(const float ms) noexcept
    {
        this->setDelay(0, ms);
    }
    void setSync1(const float index) noexcept
    {
        this->setSync(0, index);
    }
    void setWet1(const float db) noexcept
    {
        this->setWet(0, db);
    }
    void setPan1(const float percent) noexcept
    {
        this->setPan(0, percent);
    }
    void setOn2(const float on) noexcept
    {
        this->setVoice(1, on);
    }
    void setDelay2(const float ms) noexcept
    {
        this->setDelay(1, ms);
    }
    void setSync2(const float index) noexcept
    {
        this->setSync(1, index);
    }
    void setWet2(const float db) noexcept
    {
        this->setWet(1, db);
    }
    void setPan2(const float percent) noexcept
    {
        this->setPan(1, percent);
    }
    void setOn3(const float on) noexcept
    {
        this->setVoice(2, on);
    }
    void setDelay3(const float ms) noexcept
    {
        this->setDelay(2, ms);
    }
    void setSync3(const float index) noexcept
    {
        this->setSync(2, index);
    }
    void setWet3(const float db) noexcept
    {
        this->setWet(2, db);
    }
    void setPan3(const float percent) noexcept
    {
        this->setPan(2, percent);
    }
    void setOn4(const float on) noexcept
    {
        this->setVoice(3, on);
    }
    void setDelay4(const float ms) noexcept
    {
        this->setDelay(3, ms);
    }
    void setSync4(const float index) noexcept
    {
        this->setSync(3, index);
    }
    void setWet4(const float db) noexcept
    {
        this->setWet(3, db);
    }
    void setPan4(const float percent) noexcept
    {
        this->setPan(3, percent);
    }
};

}
