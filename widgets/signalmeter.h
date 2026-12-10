// -*- Mode: C++ -*-
#ifndef SIGNALMETER_H
#define SIGNALMETER_H

#include <QFrame>

class QLabel;
class MeterWidget;

class SignalMeter final
  : public QFrame
{
  Q_OBJECT
#if defined (FEATURE_REMOTE_WEB_UI)
  Q_PROPERTY (float level READ level)   // current reading, exposed for remote reflection
#endif

public:
  explicit SignalMeter (QWidget * parent = nullptr);
#if defined (FEATURE_REMOTE_WEB_UI)
  float level () const { return m_value; }
#endif

public slots:
  void setValue (float value, float valueMax);

private:
  MeterWidget * m_meter;
  QWidget * m_scale;
  QLabel * m_reading;
#if defined (FEATURE_REMOTE_WEB_UI)
  float m_value {0};
#endif
};

#endif // SIGNALMETER_H
