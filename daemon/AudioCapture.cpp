#include "AudioCapture.h"

#include "Spectrum.h"

namespace {

constexpr int WindowSamples = 2048;
constexpr int SilenceAfterMs = 200;

}

AudioCapture::AudioCapture(QObject *parent)
    : QObject(parent)
{
}

AudioCapture::~AudioCapture()
{
    stop();
}

void AudioCapture::start()
{
    if (_process)
        return;
    _samples = QVector<float>(WindowSamples, 0.0f);
    _process = new QProcess(this);
    connect(_process, &QProcess::readyReadStandardOutput, this, &AudioCapture::readSamples);
    const auto fail = [this] {
        const QString reason = QString::fromLocal8Bit(_process->readAllStandardError()).trimmed();
        stop();
        Q_EMIT failed(reason);
    };
    connect(_process, &QProcess::finished, this, fail);
    connect(_process, &QProcess::errorOccurred, this, [fail](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail();
    });
    _sinceData.start();
    _process->start(QStringLiteral("pw-cat"),
                    {QStringLiteral("--record"), QStringLiteral("--raw"), QStringLiteral("--format"), QStringLiteral("f32"),
                     QStringLiteral("--rate"), QString::number(SampleRate), QStringLiteral("--channels"), QStringLiteral("1"),
                     QStringLiteral("--latency"), QStringLiteral("20ms"), QStringLiteral("-P"),
                     QStringLiteral("{ stream.capture.sink=true node.name=peripheralsd-music media.name=\"Keyboard lighting\" application.id=org.kde.plasma-pa application.name=peripheralsd }"),
                     QStringLiteral("-")});
}

void AudioCapture::stop()
{
    if (!_process)
        return;
    _process->disconnect(this);
    _process->kill();
    _process->waitForFinished(1000);
    _process->deleteLater();
    _process = nullptr;
}

void AudioCapture::readSamples()
{
    const QByteArray data = _process->readAllStandardOutput();
    const int count = int(data.size() / sizeof(float));
    if (count <= 0)
        return;
    const auto *values = reinterpret_cast<const float *>(data.constData());
    if (count >= WindowSamples) {
        _samples = QVector<float>(values + count - WindowSamples, values + count);
    } else {
        _samples.remove(0, count);
        _samples.append(QVector<float>(values, values + count));
    }
    _sinceData.start();
}

QVector<float> AudioCapture::bands(int count)
{
    if (_samples.isEmpty())
        return QVector<float>(count, 0.0f);
    if (_sinceData.elapsed() > SilenceAfterMs)
        _samples.fill(0.0f);
    return spectrum::bandMagnitudes(_samples.constData(), int(_samples.size()), SampleRate, count, 40.0f, 16000.0f);
}
