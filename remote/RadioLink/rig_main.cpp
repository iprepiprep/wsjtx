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
// decoder (FT8). The encoder, transmit audio, slot timing and keying
// are not in rig.exe yet.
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
    if (settings.value ("PWRandSWR", false).toBool ())
      {
        rig.poll_interval |= do__pwr;
      }
    return rig;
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

  bool has_audio_device (QAudio::Mode mode, QString const& name)
  {
    for (auto const& device : QAudioDeviceInfo::availableDevices (mode))
      {
        if (device.deviceName () == name) return true;
      }
    return false;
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

      // The transmit audio. Nothing is sent to it yet: transmitting
      // needs the Send operation (L2), which is not built. It is read
      // and checked now so that a wrong name shows up at once.
      QString audio_out_name;
      AudioDevice::Channel audio_out_channel {AudioDevice::Mono};
      read_audio_settings (settings_path, "SoundOutName", "AudioOutputChannel", &audio_out_name, &audio_out_channel);
      if (parser.isSet (audio_out_option))
        {
          audio_out_name = parser.value (audio_out_option);
        }
      if (audio_out_name.isEmpty ())
        {
          say ("audio output: none is set up. See --audio-out.");
        }
      else if (!has_audio_device (QAudio::AudioOutput, audio_out_name))
        {
          say (QString {"audio output: \"%1\" is not on this PC. See --list-audio."}.arg (audio_out_name));
        }
      else
        {
          say (QString {"audio output: %1 (%2), not used until transmitting is built"}
               .arg (audio_out_name, AudioDevice::toString (audio_out_channel)));
        }

      RadioLink::Node node {&factory, radio, &receiver, have_audio ? &decoder : nullptr};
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
