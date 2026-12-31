#include "protobufhandler.h"
#include "garmincalendarmessage.h"
#include "garmindevicestatusmessage.h"
#include "garminhttpservicemessage.h"
#include "garminprotobufmessage.h"
#include "garmintransferservice.h"
#include "garminrealtimesettings.h"
#include "garmintypes.h"
#include "protobuftools.h"

#include <QtCore/QUuid>

const int MAX_CHUNK_SIZE = 375;

// Largest reassembled protobuf message we accept. Observed on the wire: 34 bytes.
const int MAX_TOTAL_PROTOBUF_LENGTH = 256 * 1024;

// Number of transfers that may wait in mChunkedFragmentsMap at the same time.
const int MAX_OPEN_TRANSFERS = 8;

ProtobufFragment::ProtobufFragment(QByteArray fragmentBytes, MessageId type)
{
    mFragmentBytes=fragmentBytes;
    mTotalLength = fragmentBytes.size();
    mMessageType = type;
}

ProtobufFragment::ProtobufFragment(QSharedPointer<GarminProtobufMessage> message)
{
    if (message->getDataOffset() !=0)
    {
        qDebug() << Q_FUNC_INFO << "Garmin: Cannot create fragment if message is not the first of the sequence";
        return;
    }
    mFragmentBytes = message->getMessageBytes();
    mTotalLength = message->getTotalProtobufLength();
    mMessageType = message->getMessageType();
}

ProtobufFragment::ProtobufFragment(QSharedPointer<ProtobufFragment> existing, QSharedPointer<GarminProtobufMessage> toMerge)
{
    if (toMerge->getDataOffset() != existing->getFragmentBytes().size())
    {
        qDebug() << Q_FUNC_INFO << "Garmin: Cannot merge fragment: incoming message has different offset than needed";
        return;
    }
    mFragmentBytes=existing->getFragmentBytes();
    mFragmentBytes.append(toMerge->getMessageBytes());
    mTotalLength=existing->getTotalLength(); // Check if this is correct - could be mFragementbytes.size?
    mMessageType = existing->mMessageType;
}


bool  ProtobufFragment::isComplete() {
    return mTotalLength == mFragmentBytes.size();
}


QSharedPointer<GarminProtobufMessage> ProtobufFragment::getNextChunk(QSharedPointer<GarminProtobufStatusMessage> protobufStatusMessage) {
    int start = protobufStatusMessage->getDataOffset() + MAX_CHUNK_SIZE;
    int length = std::min(MAX_CHUNK_SIZE, int(mFragmentBytes.size()) - start);

    return QSharedPointer<GarminProtobufMessage>(new GarminProtobufMessage(protobufStatusMessage->getCommunicator(),
        protobufStatusMessage->getRequestId(),
        start,
        mTotalLength,
        length,
        mFragmentBytes.mid(start, length),
        true,
        mMessageType));
}




int ProtobufHandler::getNextProtobufRequestId() {
        mLastProtobufRequestId = (mLastProtobufRequestId + 1) % 65536;
        return mLastProtobufRequestId;
    }

QSharedPointer<GarminProtobufMessage> ProtobufHandler::processIncoming(QSharedPointer<GarminProtobufMessage> message) {
    qDebug() << Q_FUNC_INFO;
    // The length fields are unsigned on the wire, so a huge value arrives as a negative int.
    int totalLength = message->getTotalProtobufLength();
    QSharedPointer<ProtobufFragment> existing = mChunkedFragmentsMap.value(message->getRequestId());
    int stored = existing.isNull() ? 0 : existing->getFragmentBytes().size();
    if (totalLength <= 0 || totalLength > MAX_TOTAL_PROTOBUF_LENGTH
        || stored + message->getMessageBytes().size() > MAX_TOTAL_PROTOBUF_LENGTH) {
        qDebug() << Q_FUNC_INFO << "Garmin: Refusing protobuf message, declared total length"
                 << totalLength << "stored bytes" << stored;
        if (!existing.isNull())
            mChunkedFragmentsMap.remove(message->getRequestId());
        return QSharedPointer<GarminProtobufMessage>();
    }
    QSharedPointer<ProtobufFragment> fragment = processChunkedMessage(message);
    if (fragment.isNull()) {
        qDebug() << Q_FUNC_INFO << "Garmin: processChunkedMessage returned Null";
        return  QSharedPointer<GarminProtobufMessage>();
    }
    if (fragment->isComplete()) {
        qDebug() << Q_FUNC_INFO << "Garmin: Protobuf message is complete" << message->getMessageBytes().toHex();
        mChunkedFragmentsMap.remove(message->getRequestId());
        // Message is complet now, start parsing
        QByteArray protobufPayload = fragment->getFragmentBytes();

        // Every branch below reads the tag byte and the length byte after it.
        if (protobufPayload.size() < 2) {
            qDebug() << Q_FUNC_INFO << "Garmin: Refusing protobuf payload, too short" << protobufPayload.size();
            return QSharedPointer<GarminProtobufMessage>();
        }

        const quint8 firstTag = (quint8)protobufPayload[0];
        const quint8 fieldNumber = firstTag >> 3;
        const quint8 wireType = firstTag & 0x07;

        qDebug() << Q_FUNC_INFO << "Garmin: First protobuf field:" << fieldNumber
                << "(wire type:" << wireType << ") Payload: " << protobufPayload.toHex();

        bool processed=false;
        {
            // Smart.realtime_settings_service (field 42: a two-byte tag, so fieldNumber above does
            // not see it): answers to realtime settings.
            quint32 field;
            quint8 type;
            QByteArray service;
            int next;
            if (parseField(protobufPayload, 0, field, type, service, next) && field == 42 && type == 2) {
                qDebug() << Q_FUNC_INFO << "Garmin: realtimesettings answer" << service.toHex();
                emit realtimeSettingsReceived(service);
                processed = true;
            }
        }
        if (fieldNumber==8 && wireType ==2) {
             // Device Status Message
             processed = true;
             quint8  innerLength=protobufPayload[1];
             GarminDeviceStatusMessage msg(mCommunicator);
             msg.parse(protobufPayload.mid(2, innerLength));
         }
         if (fieldNumber==49 && wireType ==2) {
             // Notification Service
             qDebug() << Q_FUNC_INFO << "Garmin: Got notifiction service messge";
         }
         if (fieldNumber==1 && wireType ==2) {
             // Calendar Service
             processed = true;
             quint8  innerLength=protobufPayload[1];
             qDebug() << Q_FUNC_INFO << "Garmin: Got calendar service message";
             GarminCalendarMessage msg(mCommunicator);
             msg.parse(protobufPayload.mid(2, innerLength), message->getRequestId(), 0);
         }
         if (fieldNumber == 2 && wireType == 2) {
             // HTTP Service, web requests the watch tunnels through the GFDI link.
             // The length after the tag is a varint, these requests are over 300 bytes.
             quint64 innerLength;
             int lengthBytes;
             if (decodeVarint(protobufPayload.mid(1), innerLength, lengthBytes)) {
                 processed = true;
                 qDebug() << Q_FUNC_INFO << "Garmin: Got http service message, length" << innerLength;
                 GarminHttpServiceMessage msg(mCommunicator, &mDataTransfers);
                 msg.parse(protobufPayload.mid(1 + lengthBytes), message->getRequestId());
             }
         }
         if (fieldNumber == 7 && wireType == 2) {
             // DataTransferService: the watch pulls chunks of a body we offered
             // as RawResponse.xferData. Answer with the chunk it asked for.
             quint64 innerLength;
             int lengthBytes;
             if (decodeVarint(protobufPayload.mid(1), innerLength, lengthBytes)) {
                 processed = true;
                 QByteArray inner = protobufPayload.mid(1 + lengthBytes, int(innerLength));
                 QByteArray answer = mDataTransfers.handleDownloadRequest(inner);
                 if (!answer.isEmpty()) {
                     // Smart.field7 = DataTransferService
                     QByteArray smart;
                     encodeFieldKey(smart, 7, 2);
                     encodeVarint(smart, quint64(answer.size()));
                     smart.append(answer);
                     mCommunicator->sendProtobufResponse(smart, message->getRequestId());
                 }
             }
         }
         if (fieldNumber == 27 && wireType == 2) {
             // Authentication service. The watch asks for OAuth keys before it uses
             // the weather records. Answer with fake keys like Gadgetbridge's
             // "fake OAuth" option, which is documented there to fix weather updates.
             // Field numbers above 15 have a two byte tag, the length byte follows it.
             const int tagBytes = (firstTag & 0x80) ? 2 : 1;
             if (protobufPayload.size() >= tagBytes + 2) {
                 const quint8 innerLength = quint8(protobufPayload[tagBytes]);
                 const QByteArray inner = protobufPayload.mid(tagBytes + 1, innerLength);
                 // AuthenticationService field 1 is the empty OAuthRequest.
                 if (!inner.isEmpty() && (quint8(inner[0]) >> 3) == 1) {
                     processed = true;
                     sendFakeOAuthResponse(message->getRequestId());
                 }
             }
         }
         if (fieldNumber == 43 && wireType == 2) {
             // File Access Service
             // This is the new sync protocol used by some watches
             // In Gadgetbridge, this needs to be enabled in the settings as it's experimental
             // We haven't implemented this yet, but might be needed to get all data from current watches.
             qDebug() << Q_FUNC_INFO << "Garmin: Watch offers new sync protocol, ignoring for now.";
         }
         if (processed) {
             qDebug() << Q_FUNC_INFO << "Garmin: Add ACK with No error";

             QSharedPointer<GarminProtobufStatusMessage> statusMessage = QSharedPointer<GarminProtobufStatusMessage>
                     (new GarminProtobufStatusMessage(message->getMessageType(),
                                                  Status::Ack,
                                                  message->getRequestId(),
                                                  message->getDataOffset(),
                                                  ProtobufChunkStatus::KEPT,
                                                  ProtobufStatusCode::NO_ERROR,
                                                  true));
             message->setStatusMessage(statusMessage);
            } else {
             qDebug() << Q_FUNC_INFO << "Garmin: Add ACK with Unknown Request ID";
             QSharedPointer<GarminProtobufStatusMessage> statusMessage = QSharedPointer<GarminProtobufStatusMessage>
                     (new GarminProtobufStatusMessage(message->getMessageType(),
                                                  Status::Ack,
                                                  message->getRequestId(),
                                                  message->getDataOffset(),
                                                  ProtobufChunkStatus::DISCARDED,
                                                  ProtobufStatusCode::UNKNOWN_REQUEST_ID,
                                                  true));
             message->setStatusMessage(statusMessage);
         }
         return message;
      }
    return QSharedPointer<GarminProtobufMessage>();
}

QSharedPointer<GarminProtobufMessage> ProtobufHandler::processIncoming(QSharedPointer<GarminProtobufStatusMessage> message) {
    // Todo: inform DataTransferhandler
    // DataTransferHandler->onDataChunkSuccessfullyReceived(message->getRequestId())
    //  Only an OK status means the chunk the watch named was kept. The Lily 2 also
    //  reports DUPLICATE_PACKET for offsets it has seen before; answering those
    //  re-sends a chunk the watch already has, and it complains again.
    if (!message->isOK()) {
        qDebug() << Q_FUNC_INFO << "Garmin: Protobuf status not OK, chunk" << int(message->getProtobufChunkStatus()) << "code" << int(message->getProtobufStatusCode());
        return QSharedPointer<GarminProtobufMessage>();
    }
    if (mChunkedFragmentsMap.contains(message->getRequestId())) {
        QSharedPointer<ProtobufFragment> fragment = mChunkedFragmentsMap.value(message->getRequestId());
        if (fragment->getTotalLength() <= (message->getDataOffset() + mMaxChunkSize)) {
            mChunkedFragmentsMap.remove(message->getRequestId());
            return QSharedPointer<GarminProtobufMessage>();
        }
        return fragment->getNextChunk(message);
    }
    return QSharedPointer<GarminProtobufMessage>();
}

QSharedPointer<ProtobufFragment> ProtobufHandler::processChunkedMessage(QSharedPointer<GarminProtobufMessage> message) {
    qDebug() << Q_FUNC_INFO << "Garmin: Process chunked message with Request ID " << message->getRequestId() << " content " << message->getMessageBytes().toHex();

    if (message->isComplete()) //comment this out if for any reason also smaller messages should end up in the map
        return QSharedPointer<ProtobufFragment>(new ProtobufFragment(message->getMessageBytes()));

    if (message->getDataOffset() == 0) { //store new messages beginning at 0, overwrite old messages
        if (mChunkedFragmentsMap.size() >= MAX_OPEN_TRANSFERS) {
            // Nothing else evicts stale entries, so drop all of them instead of growing without end.
            qDebug() << Q_FUNC_INFO << "Garmin: Too many open protobuf transfers, dropping them all";
            mChunkedFragmentsMap.clear();
        }
        mChunkedFragmentsMap.insert(message->getRequestId(),QSharedPointer<ProtobufFragment>(new ProtobufFragment(message)  ));
        qDebug() << Q_FUNC_INFO << "Garmin: Protobuf request put in queue";
    } else {
        if (mChunkedFragmentsMap.contains(message->getRequestId())) {
            QSharedPointer<ProtobufFragment> oldFragment = mChunkedFragmentsMap.value(message->getRequestId());
            const int expected = oldFragment->getFragmentBytes().size();
            if (message->getDataOffset() != expected) {
                // Replacing the entry here would drop every byte we already have and leave an
                // empty fragment that passes isComplete().
                qDebug() << Q_FUNC_INFO << "Garmin: Unexpected offset" << message->getDataOffset()
                         << "expected" << expected << ", keeping the fragment we have";
                return oldFragment;
            }
            mChunkedFragmentsMap.insert(message->getRequestId(),
                    QSharedPointer<ProtobufFragment>(new ProtobufFragment(oldFragment, message)));
        }
    }
    return mChunkedFragmentsMap.value(message->getRequestId());
}

void ProtobufHandler::sendAck(QString taskName, QSharedPointer<GarminGfdiMessage> msg) {
    if (msg.isNull())
        return;
    if (!msg->getAckByteStream().isEmpty())
        qDebug() << Q_FUNC_INFO << "Garmin: OUTGOING ACK "<< (quint16) msg->getMessageType() << ", " << msg->getAckByteStream();
    if (mCommunicator) mCommunicator->sendMessage(taskName, msg->getAckByteStream());
}

QSharedPointer<GarminProtobufMessage> ProtobufHandler::prepareProtobufRequest(QByteArray protobufPayload) {
    if (protobufPayload.isEmpty())
        return QSharedPointer<GarminProtobufMessage>();
    int requestId = getNextProtobufRequestId();
    return prepareProtobufMessage(protobufPayload, MessageId::ProtobufRequest, requestId);
}

QSharedPointer<GarminProtobufMessage> ProtobufHandler::prepareProtobufResponse(QByteArray protobufPayload, int requestId) {
    if (protobufPayload.isEmpty())
        return QSharedPointer<GarminProtobufMessage>();
    return prepareProtobufMessage(protobufPayload, MessageId::ProtobufResponse, requestId);
}

QSharedPointer<GarminProtobufMessage> ProtobufHandler::prepareProtobufMessage(QByteArray bytes, MessageId type, int requestId) {
    // This needs probably to be splitted into to functions to cater for request/response
    qDebug() << Q_FUNC_INFO << messageIdToString((quint16)type).value() << " ID " << requestId;
    if (bytes.isEmpty())
        return QSharedPointer<GarminProtobufMessage>();

    if (bytes.size() > mMaxChunkSize) {
        mChunkedFragmentsMap.insert(requestId, QSharedPointer<ProtobufFragment>(new ProtobufFragment(bytes, type)));
        return QSharedPointer<GarminProtobufMessage>(new GarminProtobufMessage(mCommunicator,
            requestId,
            0,
            bytes.size(),
            mMaxChunkSize,
            bytes.mid(0, mMaxChunkSize),
            true,
            type));
    }
    return QSharedPointer<GarminProtobufMessage>(new GarminProtobufMessage(mCommunicator, requestId, 0, bytes.size(), bytes.size(), bytes, true, type));
}

void ProtobufHandler::reset()
{
    // Request ids restart at 1 on a new connection, so old fragments must not survive one.
    mChunkedFragmentsMap.clear();
    mLastProtobufRequestId = 0;
    mDataTransfers.clear();
}

static QString randomAlphanumeric(int length)
{
    static const char alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    QString out;
    while (out.size() < length) {
        // QUuid is the only random source that works from Qt 5.6 up to Qt 6.
        const QUuid uuid = QUuid::createUuid();
        const quint8* bytes = reinterpret_cast<const quint8*>(&uuid);
        for (int i = 0; i < 16 && out.size() < length; ++i) {
            out.append(QLatin1Char(alphabet[bytes[i] % (sizeof(alphabet) - 1)]));
        }
    }
    return out;
}

// Fake OAuth keys. The watch stores them and only checks that they are present,
// it never uses them against Garmin's servers. The layout mirrors Gadgetbridge:
// UUID strings for consumerKey and oauthToken, 35 random alphanumerics for the
// two secrets, region 0 (worldwide).
void ProtobufHandler::sendFakeOAuthResponse(int requestId)
{
    // OAuthKeys: consumerKey=1, consumerSecret=2, oauthToken=3, oauthSecret=4
    QByteArray keys;
    appendStringField(keys, 1, uuidString());
    appendStringField(keys, 2, randomAlphanumeric(35));
    appendStringField(keys, 3, uuidString());
    appendStringField(keys, 4, randomAlphanumeric(35));

    // OAuthResponse: keys=1, region=2
    QByteArray oauthResponse;
    encodeFieldKey(oauthResponse, 1, 2);
    encodeVarint(oauthResponse, quint64(keys.size()));
    oauthResponse.append(keys);
    encodeFieldKey(oauthResponse, 2, 0);
    encodeVarint(oauthResponse, 0);

    // AuthenticationService: oauthResponse=2
    QByteArray authService;
    encodeFieldKey(authService, 2, 2);
    encodeVarint(authService, quint64(oauthResponse.size()));
    authService.append(oauthResponse);

    // Smart: authenticationService=27
    QByteArray smart;
    encodeFieldKey(smart, 27, 2);
    encodeVarint(smart, quint64(authService.size()));
    smart.append(authService);

    // ProtobufResponse framing, same as the HTTP service response:
    // requestId LE16, dataOffset LE32 = 0, totalProtobufLength LE32,
    // protobufDataLength LE32, protobuf bytes.
    QByteArray message;
    writeU16le(message, quint16(requestId));
    writeU32le(message, 0);
    writeU32le(message, quint32(smart.size()));
    writeU32le(message, quint32(smart.size()));
    message.append(smart);

    const QByteArray response = wrapInGfdiEnvelope(MessageId::ProtobufResponse, message);
    if (mCommunicator) {
        qDebug() << Q_FUNC_INFO << "Garmin: OUTGOING fake OAuth response" << response.toHex();
        mCommunicator->sendMessage("OAUTH RESPONSE", response);
    }
}
