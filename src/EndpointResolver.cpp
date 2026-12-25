#include "EndpointResolver.h"
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>

void EndpointResolver::cancel() {
    if (lookup != -1) {
        QHostInfo::abortHostLookup(lookup);
        lookup = -1;
    }
}

void EndpointResolver::prepare(QByteArray data) {
    cancel();
    resolveNext(QJsonDocument::fromJson(data).object());
}

void EndpointResolver::resolveNext(QJsonObject envelope) {
    const auto outputs = envelope["profile"].toObject()["outbounds"].toArray();
    for (qsizetype i = 0; i < outputs.size(); ++i) {
        const auto out = outputs.at(i).toObject();
        if (out["protocol"] != "vless")
            continue;
        const QString name = out["settings"].toObject()["address"].toString();
        if (!QHostAddress(name).isNull())
            continue;
        lookup = QHostInfo::lookupHost(name, this, [this, envelope, i](const QHostInfo &result) mutable {
            if (lookup != result.lookupId())
                return;
            lookup = -1;
            for (const auto &ip : result.addresses()) {
                if (ip.protocol() != QAbstractSocket::IPv4Protocol || ip.isLoopback() || ip.isMulticast())
                    continue;
                auto profile = envelope["profile"].toObject();
                auto outputs = profile["outbounds"].toArray();
                auto out = outputs.at(i).toObject();
                auto settings = out["settings"].toObject();
                settings["address"] = ip.toString();
                out["settings"] = settings;
                outputs[i] = out;
                profile["outbounds"] = outputs;
                envelope["profile"] = profile;
                resolveNext(std::move(envelope));
                return;
            }
            emit failed("Не удалось определить IP локации. Проверьте подключение к сети.");
        });
        return;
    }
    emit prepared(QJsonDocument(envelope).toJson(QJsonDocument::Compact));
}
