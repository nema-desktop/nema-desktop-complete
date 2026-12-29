# مستودع تحديثات نيما

## تجهيزه (مرة واحدة، لصاحب المشروع)
1. أنشئ مفتاح توقيع بدون كلمة سر:
   `gpg --batch --passphrase '' --quick-gen-key "Nema repository" rsa4096 sign never`
2. اطبعه: `gpg --armor --export-secret-keys "Nema repository"`
3. في GitHub: Settings → Secrets and variables → Actions → New repository secret باسم `GPG_PRIVATE_KEY`.
4. Settings → Pages → Source: اختر **GitHub Actions**.
5. بعد كل إصدار (tag): Actions → repository → Run workflow.

احفظ المفتاح الخاص في مكان آمن ولا ترفعه في المشروع.
التحديث يظهر للمستخدم فقط إذا زاد رقم الإصدار أو `pkgrel` في `nema/PKGBUILD`.

## إضافته للمستخدم
استبدل `USER` و`REPO` باسم حسابك ومشروعك.

Ubuntu (ولـ Debian استبدل `ubuntu` بـ `debian`):

    curl -fsSL https://USER.github.io/REPO/nema.asc | sudo tee /usr/share/keyrings/nema.asc >/dev/null
    echo "deb [signed-by=/usr/share/keyrings/nema.asc] https://USER.github.io/REPO/apt/ubuntu ./" | sudo tee /etc/apt/sources.list.d/nema.list
    sudo apt update && sudo apt install nema

Fedora:

    sudo tee /etc/yum.repos.d/nema.repo <<'END'
    [nema]
    name=Nema
    baseurl=https://USER.github.io/REPO/dnf
    gpgcheck=1
    repo_gpgcheck=1
    gpgkey=https://USER.github.io/REPO/nema.asc
    END
    sudo dnf install nema

Arch:

    curl -fsSL https://USER.github.io/REPO/nema.asc -o nema.asc
    sudo pacman-key --add nema.asc
    sudo pacman-key --lsign-key "Nema repository"
    printf '\n[nema]\nServer = https://USER.github.io/REPO/arch\n' | sudo tee -a /etc/pacman.conf
    sudo pacman -Sy nema
