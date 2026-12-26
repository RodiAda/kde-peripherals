#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QVector>

class AudioCapture : public QObject
{
    Q_OBJECT

public:
    static constexpr int SampleRate = 48000;

    explicit AudioCapture(QObject *parent = nullptr);
    ~AudioCapture() override;

    void start();
    void stop();
    QVector<float> bands(int count);

Q_SIGNALS:
    void failed(const QString &reason);

private:
    void readSamples();

    QProcess *_process = nullptr;
    QElapsedTimer _sinceData;
    QVector<float> _samples;
};
