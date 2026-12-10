#ifndef HAMLIB_TRANSCEIVER_HPP_
#define HAMLIB_TRANSCEIVER_HPP_

#include <QString>

#include "TransceiverFactory.hpp"
#include "PollingTransceiver.hpp"
#include "pimpl_h.hpp"

// hamlib transceiver and PTT mostly delegated directly to hamlib Rig class
class HamlibTransceiver final
  : public PollingTransceiver
{
  Q_OBJECT                      // for translation context

public:
  static void register_transceivers (logger_type *, TransceiverFactory::Transceivers *);
  static void unregister_transceivers ();

  explicit HamlibTransceiver (logger_type *, unsigned model_number, TransceiverFactory::ParameterPack const&,
                              QObject * parent = nullptr);
  explicit HamlibTransceiver (logger_type *, TransceiverFactory::PTTMethod ptt_type, QString const& ptt_port,
                              QObject * parent = nullptr);
  ~HamlibTransceiver ();

private:
  void load_user_settings ();
  int do_start () override;
  void do_stop () override;
  void do_frequency (Frequency, MODE, bool no_ignore) override;
  void do_tx_frequency (Frequency, MODE, bool no_ignore) override;
  void do_mode (MODE) override;
  void do_ptt (bool) override;
  void do_tune (bool) override;
#if defined (FEATURE_AUTO_ATU)
  void do_set_tuner (bool) override;
#endif

  void do_poll () override;

  bool ptt_on_ = false;
  bool do_pwr_;
  bool do_pwr2_;
  bool do_swr_;
#if defined (FEATURE_AUTO_ATU)
  bool tuner_switch_capable_ = false;   // rig supports RIG_FUNC_TUNER get+set; gates do_poll tuner read
  // ATU tune-cycle progress (RIG_OP_TUNE gives no "done" signal, so derive it: red
  // from tune start until the tuner reports settled-on again, or a safety timeout).
  qint64 atu_tune_start_ms_ = 0;
  bool atu_tuning_ = false;
  bool atu_tune_seen_off_ = false;      // tuner read not-on at least once since the tune started
#endif

  class impl;
  pimpl<impl> m_;
};

#endif
