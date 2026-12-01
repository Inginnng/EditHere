#include <QImage>
#include <QImageIOPlugin>
#include <QIODevice>
#include <QDebug>

namespace {
constexpr auto Magic = "EditHereImageTest";

class TestImageHandler : public QImageIOHandler {
public:
    bool canRead() const override { return device()->peek(17) == Magic; }

    bool supportsOption(ImageOption option) const override {
        const auto payload = device()->peek(18).right(1);
        return option == Size && (payload == "z" || payload == "p");
    }

    QVariant option(ImageOption option) const override {
        if (option != Size) return {};
        return device()->peek(18).endsWith('z') ? QSize(0, 1) : QSize(8001, 4000);
    }

    bool read(QImage *image) override {
        const auto payload = device()->readAll().right(1);
        if (payload == "z" || payload == "p") {
            qWarning("Image reader test entered read() after failed preflight");
            return false;
        }
        if (payload == "f") return false;
        *image = QImage(1, payload == "t" ? 32768 : 2, QImage::Format_RGB32);
        image->fill(Qt::blue);
        return true;
    }
};
}

class TestImagePlugin : public QImageIOPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "image_reader_test_plugin.json")
public:
    Capabilities capabilities(QIODevice *device, const QByteArray &format) const override {
        if (format == "edithere-test-image" || (format.isEmpty() && device && device->peek(17) == Magic))
            return CanRead;
        return {};
    }

    QImageIOHandler *create(QIODevice *device, const QByteArray &format) const override {
        auto *handler = new TestImageHandler;
        handler->setDevice(device);
        handler->setFormat(format);
        return handler;
    }
};

#include "image_reader_test_plugin.moc"
