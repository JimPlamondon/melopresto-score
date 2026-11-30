/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
 * Music Composition & Notation
 *
 * Copyright (C) 2021 MuseScore Limited and others
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
#include "midiinputoutputcontroller.h"

#include "midi/miditypes.h"
#include "engraving/melo/melobridge.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QRandomGenerator>

#include "log.h"

using namespace mu::notation;
using namespace muse;
using namespace muse::midi;

void MidiInputOutputController::init()
{
    startNativeLink();
    if (!midiConfiguration()->midiPortIsAvalaible()) {
        return;
    }

    checkInputConnection();
    checkOutputConnection();

    midiInPort()->availableDevicesChanged().onNotify(this, [this]() {
        checkInputConnection();
    });

    midiConfiguration()->midiInputDeviceIdChanged().onNotify(this, [this]() {
        MidiDeviceID deviceId = midiConfiguration()->midiInputDeviceId();
        Ret ret = midiInPort()->connect(deviceId);
        if (!ret) {
            LOGW() << "failed connect to input device, deviceID: " << deviceId << ", err: " << ret.text();
        }
    });

    midiOutPort()->availableDevicesChanged().onNotify(this, [this]() {
        checkOutputConnection();
    });

    midiConfiguration()->midiOutputDeviceIdChanged().onNotify(this, [this]() {
        MidiDeviceID deviceId = midiConfiguration()->midiOutputDeviceId();
        Ret ret = midiOutPort()->connect(deviceId);
        if (!ret) {
            LOGW() << "failed connect to output device, deviceID: " << deviceId << ", err: " << ret.text();
        }
    });

    midiInPort()->eventReceived().onReceive(this, [this](const muse::midi::tick_t tick, const muse::midi::Event& event) {
        if (!configuration()->isMidiInputEnabled()) {
            return;
        }

        onMidiEventReceived(tick, event);
    });
}

void MidiInputOutputController::checkInputConnection()
{
    checkConnection(midiConfiguration()->midiInputDeviceId(),
                    midiInPort()->deviceID(),
                    midiInPort()->availableDevices(),
                    [this](const muse::midi::MidiDeviceID& deviceId) {
        return midiInPort()->connect(deviceId);
    });
}

void MidiInputOutputController::checkOutputConnection()
{
    checkConnection(midiConfiguration()->midiOutputDeviceId(),
                    midiOutPort()->deviceID(),
                    midiOutPort()->availableDevices(),
                    [this](const muse::midi::MidiDeviceID& deviceId) {
        return midiOutPort()->connect(deviceId);
    });
}

void MidiInputOutputController::checkConnection(const muse::midi::MidiDeviceID& preferredDeviceId,
                                                const muse::midi::MidiDeviceID& currentDeviceId,
                                                const muse::midi::MidiDeviceList& availableDevices,
                                                const std::function<Ret(const muse::midi::MidiDeviceID&)>& connectCallback)
{
    auto containsDevice = [](const MidiDeviceList& devices, const MidiDeviceID& deviceId) {
        for (const MidiDevice& device : devices) {
            if (device.id == deviceId) {
                return true;
            }
        }

        return false;
    };

    if (!preferredDeviceId.empty() && preferredDeviceId != currentDeviceId && containsDevice(availableDevices, preferredDeviceId)) {
        Ret ret = connectCallback(preferredDeviceId);
        if (!ret) {
            LOGW() << "failed connect to device, deviceID: " << preferredDeviceId << ", err: " << ret.text();
        }

        return;
    }

    if (containsDevice(availableDevices, currentDeviceId)) {
        return;
    }

    MidiDeviceID deviceId = firstAvailableDeviceId(availableDevices);
    if (deviceId.empty()) {
        deviceId = NONE_DEVICE_ID;
    }

    Ret ret = connectCallback(deviceId);
    if (!ret) {
        LOGW() << "failed connect to device, deviceID: " << deviceId << ", err: " << ret.text();
    }
}

void MidiInputOutputController::onMidiEventReceived(const muse::midi::tick_t tick, const muse::midi::Event& event)
{
    UNUSED(tick)

    Ret ret = midiRemote()->process(event);
    if (check_ret(ret, Ret::Code::Undefined)) {
        //! NOTE Event not command, pass further
        // pass
    } else if (!ret) {
        LOGE() << "failed midi remote process, err: " << ret.toString();
        // pass
    } else {
        //! NOTE Success midi remote process (the event is command)
        return;
    }

    auto notation = globalContext()->currentNotation();
    if (notation) {
        notation->midiInput()->onMidiEventReceived(event);
    }
}

muse::midi::MidiDeviceID MidiInputOutputController::firstAvailableDeviceId(const muse::midi::MidiDeviceList& devices) const
{
    for (const muse::midi::MidiDevice& device : devices) {
        if (device.id == muse::midi::NONE_DEVICE_ID) {
            continue;
        }

        return device.id;
    }

    return muse::midi::MidiDeviceID();
}

namespace {
constexpr quint16 NATIVE_SCORE_PORT = 5504;

QJsonObject kernelNativeRequest(const QJsonObject& request)
{
    const QByteArray bytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const muse::String reply = mu::engraving::melo::nativeScoreRequest(muse::String::fromUtf8(bytes.constData()));
    const auto utf8 = reply.toUtf8();
    return QJsonDocument::fromJson(QByteArray(utf8.constChar(), utf8.size())).object();
}

QByteArray umpBytes(const QJsonValue& value)
{
    QByteArray bytes;
    for (const QJsonValue& byte : value.toArray()) {
        bytes.append(char(byte.toInt()));
    }
    return bytes;
}

QJsonArray jsonBytes(const QByteArray& bytes)
{
    QJsonArray result;
    for (unsigned char byte : bytes) {
        result.append(int(byte));
    }
    return result;
}

void appendCommand(QByteArray& packet, int code, int data, const QByteArray& payload)
{
    packet.append(char(code));
    packet.append(char(payload.size() / 4));
    packet.append(char((data >> 8) & 0xff));
    packet.append(char(data & 0xff));
    packet.append(payload);
}
}

void MidiInputOutputController::startNativeLink()
{
    if (!m_nativeSocket.bind(QHostAddress::AnyIPv4, NATIVE_SCORE_PORT)) {
        LOGE() << "Cannot listen for native Jammer on UDP port " << NATIVE_SCORE_PORT << ": " << m_nativeSocket.errorString();
        return;
    }
    m_nativeClock.start();
    QObject::connect(&m_nativeSocket, &QUdpSocket::readyRead, &m_nativeSocket, [this]() { receiveNativeDatagram(); });
    QObject::connect(&m_nativeTimer, &QTimer::timeout, &m_nativeTimer, [this]() { nativeLinkTick(); });
    m_nativeTimer.start(10);
    LOGI() << "Native Jammer-to-Score input listening on UDP port " << NATIVE_SCORE_PORT;
}

void MidiInputOutputController::nativeLinkError(const QString& message)
{
    LOGE() << "Native Jammer-to-Score: " << message;
    auto* box = new QMessageBox(QMessageBox::Warning, QStringLiteral("MeloPresto Jammer input"), message, QMessageBox::Ok);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

void MidiInputOutputController::sendNativeCommand(int code, int data, const QByteArray& payload)
{
    if (!m_nativePeerPort || payload.size() % 4 || payload.size() > 1020) {
        return;
    }
    QByteArray packet("MIDI", 4);
    appendCommand(packet, code, data, payload);
    m_nativeSocket.writeDatagram(packet, m_nativePeerAddress, m_nativePeerPort);
    m_nativeLastSent = m_nativeClock.elapsed();
}

void MidiInputOutputController::sendNativeUmp(const QByteArray& stream)
{
    int offset = 0;
    while (offset < stream.size() || (stream.isEmpty() && offset == 0)) {
        const int start = offset;
        while (offset < stream.size()) {
            const int type = (quint8(stream[offset]) >> 4);
            const int size = type == 3 || type == 4 ? 8 : type == 5 ? 16 : 0;
            if (!size || offset + size > stream.size()) {
                resetNativeLink(QStringLiteral("The native reply contained an invalid UMP packet."));
                return;
            }
            if (offset + size - start > 256) {
                break;
            }
            offset += size;
        }
        const QByteArray payload = stream.mid(start, offset - start);
        QByteArray packet("MIDI", 4);
        for (const UmpCommand& prior : m_nativeSentHistory) {
            appendCommand(packet, 0xff, prior.sequence, prior.payload);
        }
        const quint16 sequence = m_nativeNextSend++;
        appendCommand(packet, 0xff, sequence, payload);
        m_nativeSocket.writeDatagram(packet, m_nativePeerAddress, m_nativePeerPort);
        m_nativeSentHistory.push_back({ sequence, payload });
        if (m_nativeSentHistory.size() > 2) {
            m_nativeSentHistory.pop_front();
        }
        m_nativeLastSent = m_nativeClock.elapsed();
        if (stream.isEmpty()) {
            break;
        }
    }
}

void MidiInputOutputController::resetNativeLink(const QString& reason, bool notify)
{
    if (m_nativeHandle) {
        kernelNativeRequest({ { "abi", 2 }, { "op", "native_score_close" }, { "handle", qint64(m_nativeHandle) } });
        m_nativeHandle = 0;
    }
    if (m_nativeNotationInput) {
        m_nativeNotationInput->resetNativeMidiInput(m_nativeGeneration);
        m_nativeNotationInput.reset();
    }
    m_nativePeerPort = 0;
    m_nativePeerAddress = QHostAddress();
    m_nativePending.clear();
    m_nativeRecent.clear();
    m_nativeRecentOrder.clear();
    m_nativeSentHistory.clear();
    m_nativeGapSince = -1;
    m_nativeNextReceive = 0;
    m_nativeNextSend = 0;
    if (notify && !reason.isEmpty()) {
        nativeLinkError(reason);
    }
}

void MidiInputOutputController::establishNativeLink()
{
    if (m_nativeHandle) {
        kernelNativeRequest({ { "abi", 2 }, { "op", "native_score_close" }, { "handle", qint64(m_nativeHandle) } });
    }
    if (m_nativeNotationInput) {
        m_nativeNotationInput->resetNativeMidiInput(m_nativeGeneration);
        m_nativeNotationInput.reset();
    }
    ++m_nativeGeneration;
    m_nativePending.clear();
    m_nativeRecent.clear();
    m_nativeRecentOrder.clear();
    m_nativeSentHistory.clear();
    m_nativeGapSince = -1;
    m_nativeNextReceive = 0;
    m_nativeNextSend = 0;
    const quint32 muid = QRandomGenerator::global()->generate() & 0x0ffffefe;
    const QJsonObject result = kernelNativeRequest({ { "abi", 2 }, { "op", "native_score_open" }, { "muid", qint64(muid) } });
    m_nativeHandle = result.value("ok").toBool() ? quint64(result.value("result").toObject().value("handle").toInteger()) : 0;
    m_nativeLastReceived = m_nativeClock.elapsed();
    m_nativeLastSent = 0;
    if (!m_nativeHandle) {
        resetNativeLink(QStringLiteral("The Kernel could not start a native input session."));
    }
}

bool MidiInputOutputController::deliverNativeUmp(const QByteArray& bytes)
{
    if (bytes.isEmpty()) {
        return true;
    }
    const QJsonObject reply = kernelNativeRequest({ { "abi", 2 }, { "op", "native_score_receive" },
                                                      { "handle", qint64(m_nativeHandle) }, { "bytes", jsonBytes(bytes) } });
    if (!reply.value("ok").toBool()) {
        resetNativeLink(reply.value("error").toString(QStringLiteral("Native input refused the packet.")));
        return false;
    }
    const QJsonObject result = reply.value("result").toObject();
    for (const QJsonValue& outgoing : result.value("outgoing").toArray()) {
        sendNativeUmp(umpBytes(outgoing));
    }
    const QJsonValue snapshot = result.value("snapshot");
    if (snapshot.isObject()) {
        auto notation = globalContext()->currentNotation();
        if (!notation) {
            resetNativeLink(QStringLiteral("Open a score and select a MeloPresto staff before playing Jammer."));
            return false;
        }
        m_nativeNotationInput = notation->midiInput();
        const QByteArray json = QJsonDocument(snapshot.toObject()).toJson(QJsonDocument::Compact);
        muse::String error;
        if (!m_nativeNotationInput->prepareNativeMidiInput(muse::String::fromUtf8(json.constData()), m_nativeGeneration, error)) {
            resetNativeLink(QString::fromUtf8(error.toUtf8().constChar()));
            return false;
        }
        const QJsonObject confirmed = kernelNativeRequest({ { "abi", 2 }, { "op", "native_score_confirm" },
                                                              { "handle", qint64(m_nativeHandle) } });
        if (!confirmed.value("ok").toBool()) {
            resetNativeLink(confirmed.value("error").toString());
            return false;
        }
        for (const QJsonValue& outgoing : confirmed.value("result").toObject().value("outgoing").toArray()) {
            sendNativeUmp(umpBytes(outgoing));
        }
    }
    for (const QJsonValue& value : result.value("events").toArray()) {
        if (!m_nativeNotationInput) {
            resetNativeLink(QStringLiteral("Native note arrived without a selected score."));
            return false;
        }
        const QJsonObject event = value.toObject();
        NativeMidiNoteEvent note;
        note.generation = m_nativeGeneration;
        note.voice = uint16_t(event.value("voice").toInt());
        if (event.value("kind") == "note_on") {
            note.kind = NativeMidiNoteEvent::Kind::NoteOn;
            note.nPer = event.value("n_per").toInt();
            note.nGen = event.value("n_gen").toInt();
        } else if (event.value("kind") == "note_off") {
            note.kind = NativeMidiNoteEvent::Kind::NoteOff;
        } else {
            resetNativeLink(QStringLiteral("Native capture stopped at an unsupported state event."));
            return false;
        }
        muse::String error;
        if (!m_nativeNotationInput->onNativeMidiEvent(note, error)) {
            resetNativeLink(QString::fromUtf8(error.toUtf8().constChar()));
            return false;
        }
    }
    return true;
}

void MidiInputOutputController::receiveNativeDatagram()
{
    while (m_nativeSocket.hasPendingDatagrams()) {
        QByteArray datagram(m_nativeSocket.pendingDatagramSize(), Qt::Uninitialized);
        QHostAddress address;
        quint16 port = 0;
        m_nativeSocket.readDatagram(datagram.data(), datagram.size(), &address, &port);
        if (datagram.size() < 8 || datagram.size() > 1400 || datagram.size() % 4 || datagram.left(4) != "MIDI") {
            continue;
        }
        int offset = 4;
        while (offset + 4 <= datagram.size()) {
            const int code = quint8(datagram[offset]);
            const int length = quint8(datagram[offset + 1]) * 4;
            const int data = (quint8(datagram[offset + 2]) << 8) | quint8(datagram[offset + 3]);
            offset += 4;
            if (offset + length > datagram.size()) {
                break;
            }
            const QByteArray payload = datagram.mid(offset, length);
            offset += length;
            if (code == 0x01) {
                const int nameBytes = (data >> 8) * 4;
                if (nameBytes < 4 || nameBytes > 100 || length < nameBytes + 4 || length > 144) {
                    continue;
                }
                if (m_nativePeerPort && (address != m_nativePeerAddress || port != m_nativePeerPort)) {
                    continue;
                }
                m_nativePeerAddress = address;
                m_nativePeerPort = port;
                establishNativeLink();
                if (!m_nativeHandle) {
                    break;
                }
                QByteArray name("MeloPresto Score");
                name.append(QByteArray((4 - name.size() % 4) % 4, 0));
                QByteArray instance("MeloPrestoScore");
                instance.append(QByteArray((4 - instance.size() % 4) % 4, 0));
                sendNativeCommand(0x10, (name.size() / 4) << 8, name + instance);
                continue;
            }
            if (!m_nativePeerPort || address != m_nativePeerAddress || port != m_nativePeerPort) {
                continue;
            }
            m_nativeLastReceived = m_nativeClock.elapsed();
            if (code == 0xf0) {
                sendNativeCommand(0xf1);
                resetNativeLink({}, false);
                break;
            }
            if (code == 0x82) {
                if (length || data) {
                    resetNativeLink(QStringLiteral("Malformed Network MIDI session reset."));
                    break;
                }
                establishNativeLink();
                sendNativeCommand(0x83);
                sendNativeUmp({});
                continue;
            }
            if (code != 0xff) {
                continue;
            }
            const quint16 sequence = quint16(data);
            const quint16 distance = quint16(sequence - m_nativeNextReceive);
            if (distance >= 32768) {
                auto prior = m_nativeRecent.find(sequence);
                if (prior != m_nativeRecent.end() && prior->second != payload) {
                    resetNativeLink(QStringLiteral("Conflicting duplicate Network MIDI packet."));
                    break;
                }
                continue;
            }
            if (distance > 256 || (m_nativePending.count(sequence) && m_nativePending[sequence] != payload)) {
                resetNativeLink(QStringLiteral("Network MIDI packet order exceeded recovery."));
                break;
            }
            m_nativePending[sequence] = payload;
            while (m_nativePending.count(m_nativeNextReceive)) {
                const QByteArray next = m_nativePending[m_nativeNextReceive];
                m_nativePending.erase(m_nativeNextReceive);
                m_nativeRecent[m_nativeNextReceive] = next;
                m_nativeRecentOrder.push_back(m_nativeNextReceive);
                if (m_nativeRecentOrder.size() > 256) {
                    m_nativeRecent.erase(m_nativeRecentOrder.front());
                    m_nativeRecentOrder.pop_front();
                }
                ++m_nativeNextReceive;
                if (!deliverNativeUmp(next)) {
                    break;
                }
            }
            if (!m_nativePeerPort) {
                break;
            }
            m_nativeGapSince = m_nativePending.empty() ? -1 : (m_nativeGapSince < 0 ? m_nativeClock.elapsed() : m_nativeGapSince);
        }
    }
}

void MidiInputOutputController::nativeLinkTick()
{
    if (!m_nativePeerPort) {
        return;
    }
    const qint64 now = m_nativeClock.elapsed();
    if (now - m_nativeLastReceived > 1000 || (m_nativeGapSince >= 0 && now - m_nativeGapSince >= 50)) {
        resetNativeLink(QStringLiteral("Jammer connection lost or a MIDI packet was not recovered."));
        return;
    }
    if (m_nativeNotationInput) {
        auto notation = globalContext()->currentNotation();
        if (!notation || notation->midiInput() != m_nativeNotationInput) {
            resetNativeLink(QStringLiteral("Native note entry stopped because the score changed."));
            return;
        }
        muse::String error;
        if (!m_nativeNotationInput->nativeMidiInputContextValid(error)) {
            resetNativeLink(QString::fromUtf8(error.toUtf8().constChar()));
            return;
        }
    }
    if (now - m_nativeLastSent >= 10) {
        sendNativeUmp({});
    }
}
