/*
 * Giri OS — First-User Account Setup Step (giri-install-user-native)
 *
 * Collects display name, Linux username, hostname, optional profile picture,
 * and account sign-in choice (Option A: Create a password, OR Option B:
 * Continue without a password) BEFORE launching Calamares (with stock `users`
 * module removed so duplicate account setup never appears).
 *
 * SECURITY CONTRACT:
 * - Zero passwords ever placed in user.json, CLI args, env, logs, or reports.
 * - Option A writes the new password strictly to a 0600 tmpfs file inside a
 *   0700 directory for stdin delivery to chroot `chpasswd`, immediately wiped
 *   and deleted by giri-installer-create-user; autologin defaults OFF.
 * - Option B writes NO password file and NO default/temporary/empty password;
 *   target account is locked (`!`) with local autologin for that user only.
 * - Root always stays locked; SSH password login disabled; zero NOPASSWD: ALL.
 */

#include "giriglass/GiriBranding.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVBoxLayout>
#include <QWidget>

#include <sys/stat.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

namespace {

constexpr qint64 kMaxAvatarBytes = 4 * 1024 * 1024;
constexpr const char* kHandoffDir = "/run/giri-install";
constexpr const char* kHandoffJson = "/run/giri-install/user.json";
constexpr const char* kHandoffAvatar = "/run/giri-install/avatar.png";
constexpr const char* kHandoffPassword = "/run/giri-install/password.tmp";

bool isValidUsername(const QString& u) {
    static const QRegularExpression re(QStringLiteral("^[a-z_][a-z0-9_-]{0,31}$"));
    if (!re.match(u).hasMatch()) {
        return false;
    }
    static const std::set<QString> kReserved = {
        QStringLiteral("root"), QStringLiteral("giri"), QStringLiteral("user"),
        QStringLiteral("live"), QStringLiteral("nobody"), QStringLiteral("daemon"),
        QStringLiteral("bin"), QStringLiteral("sys"), QStringLiteral("sync"),
        QStringLiteral("mail"), QStringLiteral("www-data"), QStringLiteral("backup"),
        QStringLiteral("lightdm"), QStringLiteral("messagebus"), QStringLiteral("sshd"),
        QStringLiteral("sudo")
    };
    return kReserved.count(u) == 0;
}

bool isValidHostname(const QString& h) {
    static const QRegularExpression re(QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$"));
    return re.match(h).hasMatch();
}

QString suggestUsername(const QString& displayName) {
    QString out;
    for (const QChar c : displayName.toLower()) {
        if ((c >= QLatin1Char('a') && c <= QLatin1Char('z')) ||
            (c >= QLatin1Char('0') && c <= QLatin1Char('9'))) {
            out.append(c);
        } else if (out.isEmpty()) {
            continue;
        } else if (c == QLatin1Char(' ') || c == QLatin1Char('-') || c == QLatin1Char('_')) {
            break;
        }
    }
    if (out.isEmpty() || out.front().isDigit()) {
        return QStringLiteral("owner");
    }
    return isValidUsername(out.left(24)) ? out.left(24) : QStringLiteral("owner");
}

QJsonObject buildPayload(const QString& displayName,
                         const QString& username,
                         const QString& hostname,
                         bool hasAvatar,
                         bool usePassword,
                         bool autologin) {
    QJsonObject obj;
    obj.insert(QStringLiteral("schema_version"), 2);
    obj.insert(QStringLiteral("display_name"), displayName);
    obj.insert(QStringLiteral("username"), username);
    obj.insert(QStringLiteral("hostname"), hostname);
    obj.insert(QStringLiteral("account_mode"), usePassword ? QStringLiteral("password") : QStringLiteral("passwordless"));
    obj.insert(QStringLiteral("autologin"), usePassword ? autologin : true);
    obj.insert(QStringLiteral("passwordless_local_autologin"), !usePassword);
    obj.insert(QStringLiteral("has_avatar"), hasAvatar);
    return obj;
}

bool ensurePrivateDir(const QString& dirPath) {
    QFileInfo fi(dirPath);
    if (fi.isSymLink()) {
        return false;
    }
    if (!fi.exists() && !QDir().mkpath(dirPath)) {
        return false;
    }
    return ::chmod(dirPath.toLocal8Bit().constData(), 0700) == 0;
}

void wipeByteArray(QByteArray& ba) {
    if (!ba.isEmpty()) {
        volatile char* p = ba.data();
        for (qsizetype i = 0; i < ba.size(); ++i) {
            p[i] = '\0';
        }
        ba.clear();
    }
}

QPixmap renderAvatarPreview(const QImage& img, const QString& initial, int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF r(1.0, 1.0, size - 2.0, size - 2.0);
    QPainterPath clip;
    clip.addRoundedRect(r, 16.0, 16.0);
    if (!img.isNull()) {
        QImage sc = img.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int sx = std::max(0, (sc.width() - size) / 2);
        const int sy = std::max(0, (sc.height() - size) / 2);
        p.save();
        p.setClipPath(clip);
        p.drawImage(r, sc.copy(sx, sy, size, size));
        p.restore();
    } else {
        p.fillPath(clip, QColor(18, 39, 74));
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(size / 2);
        p.setFont(f);
        p.setPen(QColor(241, 245, 249));
        p.drawText(r, Qt::AlignCenter, initial.isEmpty() ? QStringLiteral("U") : initial.left(1).toUpper());
    }
    p.setPen(QPen(QColor(56, 189, 248, 190), 1.5));
    p.drawPath(clip);
    return pm;
}

class InstallUserWindow final : public QWidget {
public:
    explicit InstallUserWindow(const QString& outJson, const QString& outAvatar, const QString& outPassword, QWidget* parent = nullptr)
        : QWidget(parent)
        , m_outJson(outJson)
        , m_outAvatar(outAvatar)
        , m_outPassword(outPassword) {
        setWindowTitle(QStringLiteral("Giri OS 0.1.0-beta.1 — First Account Setup"));
        setWindowIcon(giri::glass::GiriBranding::brandIcon());
        setMinimumSize(620, 620);
        setStyleSheet(QStringLiteral(
            "QWidget { background: #080d1a; color: #f1f5f9; font-size: 13px; }"
            "QLineEdit { background: #0f1a33; border: 1px solid #243b66; border-radius: 8px; padding: 8px 10px; color: #f8fafc; }"
            "QLineEdit:focus { border-color: #38bdf8; }"
            "QRadioButton, QCheckBox { background: transparent; color: #e2e8f0; spacing: 8px; font-weight: 600; }"
            "QRadioButton::indicator { width: 16px; height: 16px; border-radius: 9px; border: 2px solid #64748b; background: #0f1a33; }"
            "QRadioButton::indicator:hover { border-color: #38bdf8; }"
            "QRadioButton::indicator:checked { border: 2px solid #38bdf8; background: #2563eb; }"
            "QCheckBox::indicator { width: 16px; height: 16px; border-radius: 4px; border: 2px solid #64748b; background: #0f1a33; }"
            "QCheckBox::indicator:hover { border-color: #38bdf8; }"
            "QCheckBox::indicator:checked { border: 2px solid #38bdf8; background: #2563eb; }"
            "QPushButton { background: #162445; border: 1px solid #2a4577; border-radius: 8px; padding: 8px 16px; color: #f1f5f9; font-weight: 600; }"
            "QPushButton:hover { background: #1f3360; border-color: #38bdf8; }"
            "QPushButton#Primary { background: #2563eb; border-color: #38bdf8; color: #ffffff; }"
            "QPushButton#Primary:hover { background: #1d4ed8; }"
            "QFrame#ModeCard { background: #0d1730; border: 1px solid #1e335c; border-radius: 10px; }"
            "QLabel#Muted { color: #94a3b8; font-size: 12px; }"
            "QLabel#Err { color: #fca5a5; font-size: 12px; }"
        ));

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(28, 22, 28, 20);
        root->setSpacing(12);

        auto* hdr = new QHBoxLayout;
        hdr->setSpacing(12);
        auto* logoLbl = new QLabel(this);
        const QPixmap mark = giri::glass::GiriBranding::loadLogoPixmap(
            giri::glass::BrandAssetVariant::SquareMarkIcon, 40, 1.0);
        if (!mark.isNull()) logoLbl->setPixmap(mark);
        hdr->addWidget(logoLbl);
        auto* titles = new QVBoxLayout;
        titles->setSpacing(2);
        auto* h1 = new QLabel(QStringLiteral("Create Your Local Account"), this);
        h1->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700; color: #f8fafc;"));
        auto* h2 = new QLabel(QStringLiteral("Giri OS 0.1.0-beta.1  •  Giri Horizon  •  Choose Password or Passwordless Setup"), this);
        h2->setObjectName(QStringLiteral("Muted"));
        titles->addWidget(h1);
        titles->addWidget(h2);
        hdr->addLayout(titles, 1);
        root->addLayout(hdr);

        auto* bodyRow = new QHBoxLayout;
        bodyRow->setSpacing(18);
        auto* avCol = new QVBoxLayout;
        avCol->setSpacing(8);
        m_avatarPreview = new QLabel(this);
        m_avatarPreview->setFixedSize(88, 88);
        m_avatarPreview->setPixmap(renderAvatarPreview({}, QStringLiteral("G"), 88));
        avCol->addWidget(m_avatarPreview, 0, Qt::AlignHCenter);
        auto* pickBtn = new QPushButton(QStringLiteral("Choose Picture..."), this);
        connect(pickBtn, &QPushButton::clicked, this, [this]() { choosePicture(); });
        auto* clearBtn = new QPushButton(QStringLiteral("Use Default"), this);
        connect(clearBtn, &QPushButton::clicked, this, [this]() {
            m_avatarImg = QImage();
            updateAvatar();
        });
        avCol->addWidget(pickBtn);
        avCol->addWidget(clearBtn);
        avCol->addStretch();
        bodyRow->addLayout(avCol);

        auto* form = new QFormLayout;
        form->setSpacing(10);
        m_nameEdit = new QLineEdit(this);
        m_nameEdit->setPlaceholderText(QStringLiteral("e.g. Abhinav Giri"));
        m_nameEdit->setAccessibleName(QStringLiteral("Display name"));
        m_userEdit = new QLineEdit(this);
        m_userEdit->setPlaceholderText(QStringLiteral("lowercase letters, digits, - or _"));
        m_userEdit->setAccessibleName(QStringLiteral("Linux username"));
        m_hostEdit = new QLineEdit(QStringLiteral("giri-horizon"), this);
        m_hostEdit->setAccessibleName(QStringLiteral("Computer hostname"));
        form->addRow(QStringLiteral("Display Name:"), m_nameEdit);
        form->addRow(QStringLiteral("Linux Username:"), m_userEdit);
        form->addRow(QStringLiteral("Computer Name:"), m_hostEdit);
        bodyRow->addLayout(form, 1);
        root->addLayout(bodyRow);

        connect(m_userEdit, &QLineEdit::textEdited, this, [this]() { m_userEdited = true; });
        connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString& txt) {
            if (!m_userEdited) {
                m_userEdit->setText(suggestUsername(txt));
            }
            updateAvatar();
        });

        // Sign-in option card: Option A (Password) vs Option B (Passwordless)
        auto* modeCard = new QFrame(this);
        modeCard->setObjectName(QStringLiteral("ModeCard"));
        auto* modeLay = new QVBoxLayout(modeCard);
        modeLay->setContentsMargins(14, 12, 14, 12);
        modeLay->setSpacing(8);

        m_modePasswordRadio = new QRadioButton(QStringLiteral("Create a password (recommended — password-protected sign-in)"), modeCard);
        m_modePasswordRadio->setAccessibleName(QStringLiteral("Create a password"));
        m_modePasswordlessRadio = new QRadioButton(QStringLiteral("Continue without a password (local automatic login)"), modeCard);
        m_modePasswordlessRadio->setAccessibleName(QStringLiteral("Continue without a password"));
        m_modePasswordRadio->setChecked(true);
        modeLay->addWidget(m_modePasswordRadio);

        m_pwFieldsWrap = new QWidget(modeCard);
        auto* pwForm = new QFormLayout(m_pwFieldsWrap);
        pwForm->setContentsMargins(24, 2, 0, 4);
        pwForm->setSpacing(8);
        m_pwEdit = new QLineEdit(m_pwFieldsWrap);
        m_pwEdit->setEchoMode(QLineEdit::Password);
        m_pwEdit->setPlaceholderText(QStringLiteral("8–256 characters (no ':' or newlines)"));
        m_pwEdit->setAccessibleName(QStringLiteral("New password"));
        m_pwConfirmEdit = new QLineEdit(m_pwFieldsWrap);
        m_pwConfirmEdit->setEchoMode(QLineEdit::Password);
        m_pwConfirmEdit->setPlaceholderText(QStringLiteral("Re-enter password to confirm"));
        m_pwConfirmEdit->setAccessibleName(QStringLiteral("Confirm password"));
        m_autologinCheck = new QCheckBox(QStringLiteral("Enable automatic local sign-in (off by default)"), m_pwFieldsWrap);
        m_autologinCheck->setChecked(false);
        pwForm->addRow(QStringLiteral("Password:"), m_pwEdit);
        pwForm->addRow(QStringLiteral("Confirm:"), m_pwConfirmEdit);
        pwForm->addRow(QString(), m_autologinCheck);
        modeLay->addWidget(m_pwFieldsWrap);

        modeLay->addWidget(m_modePasswordlessRadio);
        m_modeNoteLabel = new QLabel(modeCard);
        m_modeNoteLabel->setObjectName(QStringLiteral("Muted"));
        m_modeNoteLabel->setWordWrap(true);
        modeLay->addWidget(m_modeNoteLabel);
        root->addWidget(modeCard);

        auto updateModeUi = [this]() {
            const bool usePw = m_modePasswordRadio->isChecked();
            m_pwFieldsWrap->setVisible(usePw);
            if (!usePw) {
                m_pwEdit->clear();
                m_pwConfirmEdit->clear();
            }
            m_modeNoteLabel->setText(usePw
                ? QStringLiteral("Your password is hashed directly by PAM/chpasswd and never written to JSON, arguments, or logs. Root remains locked and SSH password login is disabled.")
                : QStringLiteral("No password is requested or assigned. Your account is created with a locked shadow entry (not empty or default), local autologin enabled, root locked, SSH password login off, and no NOPASSWD sudo rule. You can set a password later in Settings → Users & Accounts."));
            m_errLabel->clear();
        };
        connect(m_modePasswordRadio, &QRadioButton::toggled, this, [updateModeUi](bool) { updateModeUi(); });

        m_errLabel = new QLabel(this);
        m_errLabel->setObjectName(QStringLiteral("Err"));
        m_errLabel->setWordWrap(true);
        root->addWidget(m_errLabel);

        auto* btns = new QHBoxLayout;
        btns->addStretch();
        auto* cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);
        connect(cancelBtn, &QPushButton::clicked, this, []() {
            QApplication::exit(1);
        });
        auto* nextBtn = new QPushButton(QStringLiteral("Continue to Installer"), this);
        nextBtn->setObjectName(QStringLiteral("Primary"));
        nextBtn->setDefault(true);
        connect(nextBtn, &QPushButton::clicked, this, [this]() { submit(); });
        btns->addWidget(cancelBtn);
        btns->addWidget(nextBtn);
        root->addLayout(btns);
        updateModeUi();
        m_nameEdit->setFocus();
    }

private:
    QString m_outJson;
    QString m_outAvatar;
    QString m_outPassword;
    bool m_userEdited{false};
    QImage m_avatarImg;
    QLabel* m_avatarPreview{nullptr};
    QLineEdit* m_nameEdit{nullptr};
    QLineEdit* m_userEdit{nullptr};
    QLineEdit* m_hostEdit{nullptr};
    QRadioButton* m_modePasswordRadio{nullptr};
    QRadioButton* m_modePasswordlessRadio{nullptr};
    QWidget* m_pwFieldsWrap{nullptr};
    QLineEdit* m_pwEdit{nullptr};
    QLineEdit* m_pwConfirmEdit{nullptr};
    QCheckBox* m_autologinCheck{nullptr};
    QLabel* m_modeNoteLabel{nullptr};
    QLabel* m_errLabel{nullptr};

    void updateAvatar() {
        const QString ch = m_nameEdit && !m_nameEdit->text().trimmed().isEmpty()
            ? m_nameEdit->text().trimmed().left(1)
            : QStringLiteral("G");
        if (m_avatarPreview) {
            m_avatarPreview->setPixmap(renderAvatarPreview(m_avatarImg, ch, 88));
        }
    }

    void choosePicture() {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("Choose Optional Profile Picture"),
            QDir::homePath(), QStringLiteral("Images (*.png *.jpg *.jpeg)"));
        if (path.isEmpty()) return;
        const QFileInfo fi(path);
        if (!fi.exists() || !fi.isFile() || fi.isSymLink() || fi.size() <= 0 || fi.size() > kMaxAvatarBytes) {
            m_errLabel->setText(QStringLiteral("Choose a regular PNG or JPEG image under 4 MiB."));
            return;
        }
        QImageReader reader(path);
        const QByteArray fmt = reader.format().toLower();
        if (fmt != "png" && fmt != "jpeg" && fmt != "jpg") {
            m_errLabel->setText(QStringLiteral("Only PNG and JPEG profile pictures are supported."));
            return;
        }
        const QImage raw = reader.read();
        if (raw.isNull() || raw.width() < 16 || raw.height() < 16) {
            m_errLabel->setText(QStringLiteral("Selected image could not be decoded safely."));
            return;
        }
        const int side = std::min(raw.width(), raw.height());
        m_avatarImg = raw.copy((raw.width() - side) / 2, (raw.height() - side) / 2, side, side)
                          .scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        m_errLabel->clear();
        updateAvatar();
    }

    void submit() {
        QString displayName = m_nameEdit->text().trimmed();
        for (qsizetype i = displayName.size() - 1; i >= 0; --i) {
            const ushort uc = displayName[i].unicode();
            if (uc < 0x20 || uc == 0x7f || uc == ':' || uc == ',' || uc == '=') {
                displayName.remove(i, 1);
            }
        }
        const QString username = m_userEdit->text().trimmed().toLower();
        const QString hostname = m_hostEdit->text().trimmed().toLower();
        const bool usePassword = m_modePasswordRadio && m_modePasswordRadio->isChecked();
        const bool autologin = usePassword ? (m_autologinCheck && m_autologinCheck->isChecked()) : true;
        if (displayName.isEmpty() || displayName.size() > 64) {
            m_errLabel->setText(QStringLiteral("Enter a display name (1–64 characters)."));
            return;
        }
        if (!isValidUsername(username)) {
            m_errLabel->setText(QStringLiteral("Enter a valid, non-reserved Linux username (lowercase letters, digits, - or _; max 32 chars)."));
            return;
        }
        if (!isValidHostname(hostname)) {
            m_errLabel->setText(QStringLiteral("Enter a valid computer name (lowercase letters, digits, hyphens)."));
            return;
        }
        QByteArray pwBytes;
        QByteArray pwConfirmBytes;
        if (usePassword) {
            pwBytes = m_pwEdit->text().toUtf8();
            pwConfirmBytes = m_pwConfirmEdit->text().toUtf8();
            if (pwBytes.size() < 8 || pwBytes.size() > 256 ||
                pwBytes.contains(':') || pwBytes.contains('\n') || pwBytes.contains('\0')) {
                wipeByteArray(pwBytes);
                wipeByteArray(pwConfirmBytes);
                m_errLabel->setText(QStringLiteral("Password must be 8–256 bytes and cannot contain ':', newlines, or NUL."));
                return;
            }
            if (pwBytes != pwConfirmBytes) {
                wipeByteArray(pwBytes);
                wipeByteArray(pwConfirmBytes);
                m_errLabel->setText(QStringLiteral("Passwords do not match."));
                return;
            }
            wipeByteArray(pwConfirmBytes);
        }

        const QFileInfo jfi(m_outJson);
        if (!ensurePrivateDir(jfi.absolutePath())) {
            wipeByteArray(pwBytes);
            m_errLabel->setText(QStringLiteral("Failed to secure private handoff directory."));
            return;
        }
        bool savedAvatar = false;
        if (!m_avatarImg.isNull()) {
            QSaveFile avFile(m_outAvatar);
            if (!avFile.open(QIODevice::WriteOnly) || !m_avatarImg.save(&avFile, "PNG") || !avFile.commit()) {
                wipeByteArray(pwBytes);
                m_errLabel->setText(QStringLiteral("Failed to write profile picture handoff file."));
                return;
            }
            (void)QFile::setPermissions(m_outAvatar, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            savedAvatar = true;
        } else {
            QFile::remove(m_outAvatar);
        }

        if (usePassword) {
            QSaveFile pf(m_outPassword);
            if (!pf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                wipeByteArray(pwBytes);
                m_errLabel->setText(QStringLiteral("Failed to stage temporary password file."));
                return;
            }
            pwBytes.append('\n');
            const qint64 written = pf.write(pwBytes);
            const bool okCommit = (written == pwBytes.size()) && pf.commit();
            wipeByteArray(pwBytes);
            m_pwEdit->clear();
            m_pwConfirmEdit->clear();
            if (!okCommit) {
                QFile::remove(m_outPassword);
                m_errLabel->setText(QStringLiteral("Failed to save temporary password handoff file."));
                return;
            }
            (void)QFile::setPermissions(m_outPassword, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        } else {
            QFile::remove(m_outPassword);
        }

        const QJsonObject payload = buildPayload(displayName, username, hostname, savedAvatar, usePassword, autologin);
        QSaveFile jf(m_outJson);
        if (!jf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QFile::remove(m_outPassword);
            m_errLabel->setText(QStringLiteral("Failed to write installer account handoff file."));
            return;
        }
        jf.write(QJsonDocument(payload).toJson(QJsonDocument::Compact));
        if (!jf.commit()) {
            QFile::remove(m_outPassword);
            m_errLabel->setText(QStringLiteral("Failed to save installer account handoff file."));
            return;
        }
        (void)QFile::setPermissions(m_outJson, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QApplication::exit(0);
    }
};

}  // namespace

int main(int argc, char** argv) {
    bool verify = false;
    QString outJson = QString::fromLatin1(kHandoffJson);
    QString outAvatar = QString::fromLatin1(kHandoffAvatar);
    QString outPassword = QString::fromLatin1(kHandoffPassword);
    for (int i = 1; i < argc; ++i) {
        const std::string a(argv[i]);
        if (a == "--verify") verify = true;
        else if (a == "--out-json" && i + 1 < argc) outJson = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--out-avatar" && i + 1 < argc) outAvatar = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--out-password" && i + 1 < argc) outPassword = QString::fromLocal8Bit(argv[++i]);
    }
    if (verify) {
        const QJsonObject pLess = buildPayload(QStringLiteral("Test Owner"), QStringLiteral("owner"), QStringLiteral("giri-horizon"), false, false, true);
        const QJsonObject pPw = buildPayload(QStringLiteral("Test Owner"), QStringLiteral("owner"), QStringLiteral("giri-horizon"), false, true, false);
        const bool ok = isValidUsername(QStringLiteral("owner")) &&
                        !isValidUsername(QStringLiteral("root")) &&
                        !isValidUsername(QStringLiteral("giri")) &&
                        !isValidUsername(QStringLiteral("live")) &&
                        isValidHostname(QStringLiteral("giri-horizon")) &&
                        !pLess.contains(QStringLiteral("password")) &&
                        !pLess.contains(QStringLiteral("confirm_password")) &&
                        pLess.value(QStringLiteral("account_mode")).toString() == QStringLiteral("passwordless") &&
                        pLess.value(QStringLiteral("passwordless_local_autologin")).toBool() &&
                        !pPw.contains(QStringLiteral("password")) &&
                        pPw.value(QStringLiteral("account_mode")).toString() == QStringLiteral("password") &&
                        !pPw.value(QStringLiteral("autologin")).toBool() &&
                        !pPw.value(QStringLiteral("passwordless_local_autologin")).toBool();
        if (!ok) {
            std::cerr << "GIRI_INSTALL_USER_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_INSTALL_USER_NATIVE_OK\n";
        return 0;
    }
    QApplication app(argc, argv);
    (void)kHandoffDir;
    InstallUserWindow win(outJson, outAvatar, outPassword);
    win.show();
    return app.exec();
}
