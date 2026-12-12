//
// rig.exe - the Radio Node of WSJT-X (remote/doc/SAD.md Part 2).
//
// Runs on the PC that is wired to the radio, has no operator
// interface, and gives wsjtx.exe on another PC control of the radio
// through the radio link (remote/RadioLink/Link.hpp).
//
// Built so far: control of the radio's dial frequency and antenna
// tuner, reporting of the radio's state, the spectrum of the receive
// audio for the waterfall and the signal meter of wsjtx.exe, and the
// decoder and transmitting (both FT8 only), with the protection of
// the radio: high-SWR stop, sub-band limit and transmit inhibit.
//
// The radio is the one set up in wsjtx.exe on the same PC: rig.exe reads
// the radio settings from the settings file of wsjtx.exe (or from the
// file given with --settings) and uses the same rig control code, so
// every radio that works with wsjtx.exe works with rig.exe.
//
#include <iostream>
#include <locale>
#include <exception>

#include <boost/log/core.hpp>
#include <boost/log/trivial.hpp>
#include <boost/log/expressions.hpp>

#include <QCoreApplication>
#include <QCommandLineParser>
#include <QCommandLineOption>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QHostAddress>
#include <QDateTime>
#include <QVariant>
#include <QMetaType>
#include <QMetaObject>
#include <QStringList>

#include "revision_utils.hpp"
#include "Transceiver/Transceiver.hpp"
#include "Transceiver/TransceiverFactory.hpp"
#include "remote/RadioLink/RadioLinkTransceiver.hpp"
#include "remote/RadioLink/Link.hpp"
#include "remote/RadioLink/Wire.hpp"
#include "remote/RadioLink/Node.hpp"
#include "remote/RadioLink/Receiver.hpp"
#include "remote/RadioLink/Decoder.hpp"
#include "remote/RadioLink/Transmitter.hpp"
#include "Audio/AudioDevice.hpp"
#include "remote/RadioLink/Service.hpp"

#if defined (Q_OS_WIN)
// last, so that its macros cannot change the headers above
#include <windows.h>
#endif

namespace
{
  // one line to the console, time first, written out at once so that
  // a captured log can be followed while rig.exe runs
  void say (QString const& line)
  {
    std::cout << QDateTime::currentDateTimeUtc ().toString ("yyyy-MM-dd hh:mm:ss.zzz").toStdString ()
              << "Z " << line.toStdString () << std::endl;
  }

  // the settings file of wsjtx.exe on this PC, see settings_path () in MultiSettings.cpp
  QString ws_settings_path ()
  {
    QDir directory {QStandardPaths::writableLocation (QStandardPaths::GenericConfigLocation)};
#if defined (Q_OS_WIN)
    // only Windows keeps the file in a directory named after the program
    directory.setPath (directory.absoluteFilePath ("WSJT-X"));
#endif
    return directory.absoluteFilePath ("WSJT-X.ini");
  }

  // The radio settings as wsjtx.exe saves and reads them
  // (Configuration::impl::read_settings () and gather_rig_data ()).
  TransceiverFactory::ParameterPack read_radio_settings (QString const& path)
  {
    QSettings settings {path, QSettings::IniFormat};
    settings.beginGroup ("Configuration");

    TransceiverFactory::ParameterPack rig;
    rig.rig_name = settings.value ("Rig", TransceiverFactory::basic_transceiver_name_).toString ();
    rig.tci_port = settings.value ("CATTCIPort", "").toString ();
    rig.network_port = settings.value ("CATNetworkPort").toString ();
    rig.usb_port = settings.value ("CATUSBPort").toString ();
    rig.serial_port = settings.value ("CATSerialPort").toString ();
    rig.baud = settings.value ("CATSerialRate", 4800).toInt ();
    rig.data_bits = settings.value ("CATDataBits", QVariant::fromValue (TransceiverFactory::default_data_bits)).value<TransceiverFactory::DataBits> ();
    rig.stop_bits = settings.value ("CATStopBits", QVariant::fromValue (TransceiverFactory::default_stop_bits)).value<TransceiverFactory::StopBits> ();
    rig.handshake = settings.value ("CATHandshake", QVariant::fromValue (TransceiverFactory::handshake_default)).value<TransceiverFactory::Handshake> ();
    rig.force_dtr = settings.value ("CATForceDTR", false).toBool ();
    rig.dtr_high = settings.value ("DTR", false).toBool ();
    rig.force_rts = settings.value ("CATForceRTS", false).toBool ();
    rig.rts_high = settings.value ("RTS", false).toBool ();
    rig.ptt_type = settings.value ("PTTMethod", QVariant::fromValue (TransceiverFactory::PTT_method_VOX)).value<TransceiverFactory::PTTMethod> ();
    rig.audio_source = settings.value ("TXAudioSource", QVariant::fromValue (TransceiverFactory::TX_audio_source_front)).value<TransceiverFactory::TXAudioSource> ();
    rig.ptt_port = settings.value ("PTTport").toString ();
    rig.split_mode = settings.value ("SplitMode", QVariant::fromValue (TransceiverFactory::split_mode_none)).value<TransceiverFactory::SplitMode> ();
    rig.poll_interval = settings.value ("Polling", 0).toInt ();
    // The power and SWR readings are always taken: whether they are
    // shown is a setting of wsjtx.exe on the other PC ("Read and
    // display PWR and SWR"), and the high-SWR stop here needs them.
    // Not for the kinds of rig control for which wsjtx.exe does not
    // offer that setting (Configuration::impl::set_rig_invariants ()).
    auto readings = true;
    for (auto const * name : {"OmniRig", "DX Lab", "Ham Radio", "Kenwood TS-480", "Kenwood TS-850", "Kenwood TS-870"})
      {
        if (rig.rig_name.startsWith (name)) readings = false;
      }
    if (readings)
      {
        rig.poll_interval |= do__pwr;
      }
    return rig;
  }

  // Where a signal may be when the settings do not say: the amateur
  // bands from 2200 m to 23 cm, each as wide as it is anywhere in the world.
  char const * const default_tx_ranges {
    "0.1357-0.1378, 0.472-0.479, 1.8-2.0, 3.5-4.0, 5.25-5.45, 7.0-7.3, 10.1-10.15, 14.0-14.35"
    ", 18.068-18.168, 21.0-21.45, 24.89-24.99, 28.0-29.7, 50-54, 70-70.5, 144-148, 219-225"
    ", 420-450, 902-928, 1240-1300"};

  // "14.0-14.35, 7.0-7.3" (MHz) as ranges in Hz. False when it cannot be read.
  bool parse_tx_ranges (QString const& text, QList<RadioLink::Protection::Range> * ranges)
  {
    ranges->clear ();
    for (auto const& item : text.split (',', Qt::SkipEmptyParts))
      {
        auto const ends = item.trimmed ().split ('-');
        auto ok_low = false, ok_high = false;
        auto const low = 2 == ends.size () ? ends[0].trimmed ().toDouble (&ok_low) : 0.;
        auto const high = 2 == ends.size () ? ends[1].trimmed ().toDouble (&ok_high) : 0.;
        if (!ok_low || !ok_high || low < 0. || high <= low || high > 1e6) return false;
        ranges->append ({static_cast<Radio::Frequency> (low * 1e6 + .5), static_cast<Radio::Frequency> (high * 1e6 + .5)});
      }
    return !ranges->isEmpty ();
  }

  // The protection of the radio, from the group [RadioNode] of the
  // settings file. wsjtx.exe does not use that group and leaves it alone.
  //   SwrLimit=2.5            the high-SWR stop; 0 for none
  //   TxRanges=14.0-14.35, 7.0-7.3   where a signal may be, in MHz; "any" for no limit
  //   TxInhibit=true          nothing is transmitted
  // False, with the reason, when a value cannot be read: rig.exe then
  // does not start, so that a slip of the pen does not switch protection off.
  bool read_protection (QString const& path, RadioLink::Protection * protection, QString * ranges_text, QString * why)
  {
    QSettings settings {path, QSettings::IniFormat};
    settings.beginGroup ("RadioNode");

    auto ok = false;
    auto const swr = settings.value ("SwrLimit", 2.5).toDouble (&ok);
    if (!ok || swr < 0. || (swr > 0. && swr < 1.) || swr > 100.)
      {
        *why = "SwrLimit must be 0 (no high-SWR stop) or an SWR from 1.0";
        return false;
      }
    protection->swrLimitTimes100 = static_cast<unsigned> (swr * 100. + .5);

    // a list with commas is read as several values
    *ranges_text = settings.value ("TxRanges", default_tx_ranges).toStringList ().join (", ").simplified ();
    if (!ranges_text->compare ("any", Qt::CaseInsensitive))
      {
        protection->txRanges.clear ();
      }
    else if (!parse_tx_ranges (*ranges_text, &protection->txRanges))
      {
        *why = "TxRanges must be \"any\" or ranges in MHz such as 14.0-14.35, 7.0-7.3";
        return false;
      }

    auto const inhibit = settings.value ("TxInhibit", false).toString ().trimmed ().toLower ();
    if ("true" != inhibit && "false" != inhibit && "1" != inhibit && "0" != inhibit)
      {
        *why = "TxInhibit must be true or false";
        return false;
      }
    protection->inhibit = "true" == inhibit || "1" == inhibit;
    return true;
  }

  // The mode the radio is put into: "Mode" on the Radio tab of the
  // settings of wsjtx.exe, saved as "DataMode". The value is of a type
  // of wsjtx.exe that rig.exe does not have, so the line is read as
  // text. By hand it can also be written as DataMode=Data, USB or None.
  // False when the line cannot be understood.
  bool read_rig_mode (QString const& path, Transceiver::MODE * mode, QString * name)
  {
    *mode = Transceiver::UNK;
    *name = "None";
    QFile file {path};
    if (!file.open (QIODevice::ReadOnly | QIODevice::Text)) return true; // no settings, said elsewhere
    auto in_group = false;
    while (!file.atEnd ())
      {
        auto const line = QString::fromUtf8 (file.readLine ()).trimmed ();
        if (line.startsWith ('['))
          {
            in_group = "[Configuration]" == line;
            continue;
          }
        if (!in_group || !line.startsWith ("DataMode=")) continue;
        auto const value = line.mid (9).trimmed ();
        // wsjtx.exe writes some letters of the name as \xNN
        auto plain = value;
        plain.replace ("\\x64", "d").replace ("\\x61", "a");
        if (plain.contains ("data_mode_data") || !value.compare ("Data", Qt::CaseInsensitive)
            || !value.compare ("Data/Pkt", Qt::CaseInsensitive))
          {
            *mode = Transceiver::DIG_U;
            *name = "Data/Pkt";
          }
        else if (plain.contains ("data_mode_USB") || !value.compare ("USB", Qt::CaseInsensitive))
          {
            *mode = Transceiver::USB;
            *name = "USB";
          }
        else if (!plain.contains ("data_mode_none") && value.compare ("None", Qt::CaseInsensitive))
          {
            return false;
          }
        return true;
      }
    return true;
  }

  // An audio device as wsjtx.exe saves it (Configuration::impl::write_settings ()):
  // the input under "SoundInName" and "AudioInputChannel", the output
  // under "SoundOutName" and "AudioOutputChannel".
  void read_audio_settings (QString const& path, char const * name_key, char const * channel_key
                            , QString * device_name, AudioDevice::Channel * channel)
  {
    QSettings settings {path, QSettings::IniFormat};
    settings.beginGroup ("Configuration");
    *device_name = settings.value (name_key).toString ();
    auto const channel_name = settings.value (channel_key, "Mono").toString ();
    // a radio that carries its own audio (TCI) saves no channel of a sound card
    *channel = "Left" == channel_name || "Right" == channel_name || "Both" == channel_name
      ? AudioDevice::fromString (channel_name) : AudioDevice::Mono;
  }

  void register_types ()
  {
    // what rig control and the radio link pass between threads
    qRegisterMetaType<Transceiver::TransceiverState> ("Transceiver::TransceiverState");
    RadioLink::registerMetaTypes ();

    // what the radio settings of wsjtx.exe hold besides plain values
    qRegisterMetaTypeStreamOperators<TransceiverFactory::DataBits> ("TransceiverFactory::DataBits");
    qRegisterMetaTypeStreamOperators<TransceiverFactory::StopBits> ("TransceiverFactory::StopBits");
    qRegisterMetaTypeStreamOperators<TransceiverFactory::Handshake> ("TransceiverFactory::Handshake");
    qRegisterMetaTypeStreamOperators<TransceiverFactory::PTTMethod> ("TransceiverFactory::PTTMethod");
    qRegisterMetaTypeStreamOperators<TransceiverFactory::TXAudioSource> ("TransceiverFactory::TXAudioSource");
    qRegisterMetaTypeStreamOperators<TransceiverFactory::SplitMode> ("TransceiverFactory::SplitMode");
  }

#if defined (Q_OS_WIN)
  // Ctrl+C and Ctrl+Break end rig.exe in an orderly way, so that rig
  // control lets go of the radio
  BOOL WINAPI console_handler (DWORD event)
  {
    if (CTRL_C_EVENT == event || CTRL_BREAK_EVENT == event)
      {
        QMetaObject::invokeMethod (QCoreApplication::instance (), "quit", Qt::QueuedConnection);
        return TRUE;
      }
    return FALSE;
  }
#endif
}

int main (int argc, char * argv[])
{
  QCoreApplication application {argc, argv};
  try
    {
#if defined (Q_OS_WIN)
      // the log is written as UTF-8; tell the console, so that names
      // of audio devices with characters such as (R) show correctly
      SetConsoleOutputCP (CP_UTF8);
#endif
      // as wsjtx.exe: the classic locale for the C and C++ libraries
      std::locale::global (std::locale::classic ());

      application.setApplicationName ("rig");
      application.setApplicationVersion (version ());

      QCommandLineParser parser;
      parser.setApplicationDescription ("\nrig - the Radio Node of WSJT-X. Runs on the PC that is wired to the radio and"
                                        "\ngives wsjtx.exe on another PC control of the radio.");
      parser.addHelpOption ();
      parser.addVersionOption ();
      QCommandLineOption settings_option {QStringList {} << "s" << "settings"
          , "Take the radio settings from <file>, a settings file of wsjtx.exe. "
            "Without this option the settings of wsjtx.exe on this PC are used."
          , "file"};
      parser.addOption (settings_option);
      QCommandLineOption listen_option {QStringList {} << "a" << "listen"
          , "Accept connections on <address> of this PC only. Without this option "
            "connections are accepted on every address."
          , "address"};
      parser.addOption (listen_option);
      QCommandLineOption port_option {QStringList {} << "p" << "port"
          , QString {"Listen on TCP <port>. Without this option port %1 is used."}.arg (RadioLink::Wire::defaultPort)
          , "port"};
      parser.addOption (port_option);
      QCommandLineOption list_option {"list-rigs", "List the names of the radios that can be controlled, then exit."};
      parser.addOption (list_option);
      QCommandLineOption audio_option {"audio-in"
          , "Take the receive audio from the audio input <name> of this PC. Without this "
            "option the audio input of the settings is used."
          , "name"};
      parser.addOption (audio_option);
      QCommandLineOption audio_out_option {"audio-out"
          , "Send the transmit audio to the audio output <name> of this PC. Without this "
            "option the audio output of the settings is used."
          , "name"};
      parser.addOption (audio_out_option);
      QCommandLineOption audio_file_option {"audio-file"
          , "For trying things out without a radio: take the receive audio from the WAV "
            "<file> (12000 Hz, 16 bit, one channel, as wsjtx.exe saves them) in place of "
            "an audio input. It is played once in every slot."
          , "file"};
      parser.addOption (audio_file_option);
      QCommandLineOption inhibit_option {"inhibit-tx"
          , "Transmit nothing, whatever wsjtx.exe asks for. The same as TxInhibit=true in "
            "the group [RadioNode] of the settings."};
      parser.addOption (inhibit_option);
      QCommandLineOption list_audio_option {"list-audio", "List the names of the audio inputs and outputs of this PC, then exit."};
      parser.addOption (list_audio_option);
      QCommandLineOption verbose_option {"verbose", "Also show the informational messages of rig control."};
      parser.addOption (verbose_option);
      parser.process (application);

      // rig control reports through the logging library; show what matters on the console
      auto const level = parser.isSet (verbose_option) ? boost::log::trivial::info : boost::log::trivial::warning;
      boost::log::core::get ()->set_filter (boost::log::trivial::severity >= level);

      register_types ();
      TransceiverFactory factory;

      if (parser.isSet (list_option))
        {
          for (auto const& name : factory.supported_transceivers ().keys ())
            {
              if (name != RadioLinkTransceiver::rig_name)
                {
                  std::cout << name.toStdString () << std::endl;
                }
            }
          return 0;
        }

      if (parser.isSet (list_audio_option))
        {
          std::cout << "Audio inputs (SoundInName, --audio-in):" << std::endl;
          for (auto const& device : QAudioDeviceInfo::availableDevices (QAudio::AudioInput))
            {
              std::cout << "  " << device.deviceName ().toStdString () << std::endl;
            }
          std::cout << "Audio outputs (SoundOutName, --audio-out):" << std::endl;
          for (auto const& device : QAudioDeviceInfo::availableDevices (QAudio::AudioOutput))
            {
              std::cout << "  " << device.deviceName ().toStdString () << std::endl;
            }
          return 0;
        }

      QHostAddress address {QHostAddress::Any};
      if (parser.isSet (listen_option) && !address.setAddress (parser.value (listen_option)))
        {
          std::cerr << "rig: \"" << parser.value (listen_option).toStdString () << "\" is not an address" << std::endl;
          return 1;
        }
      quint16 port {RadioLink::Wire::defaultPort};
      if (parser.isSet (port_option))
        {
          bool ok {false};
          port = parser.value (port_option).toUShort (&ok);
          if (!ok || !port)
            {
              std::cerr << "rig: \"" << parser.value (port_option).toStdString () << "\" is not a port" << std::endl;
              return 1;
            }
        }

      auto const settings_path = parser.isSet (settings_option)
        ? QFileInfo {parser.value (settings_option)}.absoluteFilePath ()
        : ws_settings_path ();
      auto const radio = read_radio_settings (settings_path);
      RadioLink::Protection protection;
      QString tx_ranges_text;
      {
        QString why;
        if (!read_protection (settings_path, &protection, &tx_ranges_text, &why))
          {
            std::cerr << "rig: [RadioNode] in " << QDir::toNativeSeparators (settings_path).toStdString ()
                      << ": " << why.toStdString () << std::endl;
            return 2;
          }
      }
      if (parser.isSet (inhibit_option)) protection.inhibit = true;
      auto rig_mode = Transceiver::UNK;
      QString rig_mode_name;
      if (!read_rig_mode (settings_path, &rig_mode, &rig_mode_name))
        {
          std::cerr << "rig: DataMode in " << QDir::toNativeSeparators (settings_path).toStdString ()
                    << " must be Data, USB or None" << std::endl;
          return 2;
        }
      auto const no_readings = !(radio.poll_interval & do__pwr);

      say (QString {"rig %1 - WSJT-X Radio Node"}.arg (application.applicationVersion ()));
      say (QString {"radio settings: %1"}.arg (QDir::toNativeSeparators (settings_path))
           + QString {QFileInfo::exists (settings_path) ? "" : " (not found, no radio is set up)"});
      if (radio.rig_name == RadioLinkTransceiver::rig_name)
        {
          std::cerr << "rig: the radio settings name the Radio Node itself as the radio. Set up the real radio"
            " in wsjtx.exe on this PC, or give a settings file that names it with --settings." << std::endl;
          return 2;
        }
      if (!factory.supported_transceivers ().contains (radio.rig_name))
        {
          std::cerr << "rig: the radio settings name a radio that is not known: \""
                    << radio.rig_name.toStdString () << "\". See --list-rigs." << std::endl;
          return 2;
        }
      say (QString {"radio: %1"}.arg (radio.rig_name));
      say (Transceiver::UNK == rig_mode
           ? QString {"radio mode: left as it is at the radio (DataMode is None)"}
           : QString {"radio mode: the radio is put into %1"}.arg (rig_mode_name));

      // the receive audio, for the waterfall and the signal meter of wsjtx.exe
      QString audio_name;
      AudioDevice::Channel audio_channel {AudioDevice::Mono};
      read_audio_settings (settings_path, "SoundInName", "AudioInputChannel", &audio_name, &audio_channel);
      if (parser.isSet (audio_option))
        {
          audio_name = parser.value (audio_option);
        }
      auto const audio_device = RadioLink::Receiver::findDevice (audio_name);
      if (parser.isSet (audio_file_option))
        {
          // said below
        }
      else if (audio_device.isNull ())
        {
          say (audio_name.isEmpty ()
               ? QString {"audio input: none is set up, so there is no waterfall and nothing is decoded. See --audio-in."}
               : QString {"audio input: \"%1\" is not on this PC, so there is no waterfall and nothing is decoded. See --list-audio."}.arg (audio_name));
        }
      else
        {
          say (QString {"audio input: %1 (%2)"}.arg (audio_name, AudioDevice::toString (audio_channel)));
        }
      RadioLink::Receiver receiver {audio_device, audio_channel};
      auto have_audio = !audio_device.isNull ();
      if (parser.isSet (audio_file_option))
        {
          auto const path = QFileInfo {parser.value (audio_file_option)}.absoluteFilePath ();
          QString why;
          if (!receiver.setAudioFile (path, &why))
            {
              std::cerr << "rig: cannot use " << QDir::toNativeSeparators (path).toStdString ()
                        << " as receive audio: " << why.toStdString () << std::endl;
              return 2;
            }
          have_audio = true;
          say (QString {"audio input: replaced by the recording %1, played once in every slot"}
               .arg (QDir::toNativeSeparators (path)));
        }

      // The decoder for that audio. Like wsjtx.exe with its --rig-name,
      // every rig.exe on this PC (one per port) has shared memory and
      // folders of its own.
      auto const instance_name = RadioLink::Wire::defaultPort == port
        ? QString {"WSJT-X Radio Node"} : QString {"WSJT-X Radio Node %1"}.arg (port);
      QDir const decoder_dir {QDir {QStandardPaths::writableLocation (QStandardPaths::GenericDataLocation)}
                                .absoluteFilePath (instance_name)};
      RadioLink::Decoder decoder {instance_name, decoder_dir, decoder_dir.absoluteFilePath ("temp")};

      // the transmit audio
      QString audio_out_name;
      AudioDevice::Channel audio_out_channel {AudioDevice::Mono};
      read_audio_settings (settings_path, "SoundOutName", "AudioOutputChannel", &audio_out_name, &audio_out_channel);
      if (parser.isSet (audio_out_option))
        {
          audio_out_name = parser.value (audio_out_option);
        }
      auto const audio_out_device = RadioLink::Transmitter::findDevice (audio_out_name);
      if (audio_out_device.isNull ())
        {
          say (audio_out_name.isEmpty ()
               ? QString {"audio output: none is set up, so nothing can be transmitted. See --audio-out."}
               : QString {"audio output: \"%1\" is not on this PC, so nothing can be transmitted. See --list-audio."}.arg (audio_out_name));
        }
      else
        {
          say (QString {"audio output: %1 (%2)"}.arg (audio_out_name, AudioDevice::toString (audio_out_channel)));
        }
      RadioLink::Transmitter transmitter {audio_out_device, audio_out_channel};

      // the protection of the radio
      QDir {}.mkpath (decoder_dir.absolutePath ()); // so that the file can be put there
      protection.inhibitFile = decoder_dir.absoluteFilePath ("tx-inhibit");
      say (protection.swrLimitTimes100
           ? QString {"protection: a message is ended when the radio reports an SWR above %1%2"}
               .arg (protection.swrLimitTimes100 / 100., 0, 'f', 1)
               .arg (no_readings ? " (but with this kind of rig control there are no power and SWR readings)" : "")
           : QString {"protection: no high-SWR stop (SwrLimit=0)"});
      say (protection.txRanges.isEmpty ()
           ? QString {"protection: no sub-band limit (TxRanges=any)"}
           : QString {"protection: transmitting only in %1 MHz"}.arg (tx_ranges_text));
      say (QString {"protection: transmit inhibit %1; it is also on while the file %2 exists"}
           .arg (protection.inhibit ? "on" : "off", QDir::toNativeSeparators (protection.inhibitFile)));

      RadioLink::Node node {&factory, radio, &receiver, have_audio ? &decoder : nullptr, &transmitter};
      node.setProtection (protection);
      node.setRigMode (rig_mode);
      RadioLink::Service service {&node, node.instance ()};
      QObject::connect (&node, &RadioLink::Node::note, &say);
      QObject::connect (&service, &RadioLink::Service::note, &say);

      if (!service.listen (address, port))
        {
          std::cerr << "rig: cannot listen on " << address.toString ().toStdString () << ':' << port
                    << ": " << service.errorString ().toStdString () << std::endl;
          return 3;
        }
      say (QString {"listening on %1:%2 (the link has no authentication yet)"}.arg (address.toString ()).arg (port));

#if defined (Q_OS_WIN)
      SetConsoleCtrlHandler (console_handler, TRUE);
#endif

      node.open ();
      auto const result = application.exec ();
      say ("stopping");
      return result;
    }
  catch (std::exception const& e)
    {
      std::cerr << "rig: " << e.what () << std::endl;
    }
  catch (...)
    {
      std::cerr << "rig: unexpected error" << std::endl;
    }
  return 1;
}
