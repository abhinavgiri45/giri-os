import QtQuick 2.0
import calamares.slideshow 1.0

Presentation {
    id: presentation

    property int slideIndex: 0

    Rectangle {
        anchors.fill: parent
        color: "#080c1a"
    }

    Timer {
        interval: 7500
        running: presentation.activatedInCalamares
        repeat: true
        onTriggered: presentation.goToNextSlide()
    }

    Slide {
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#050914" }
                GradientStop { position: 0.5; color: "#0a152e" }
                GradientStop { position: 1.0; color: "#060c1c" }
            }
            Column {
                anchors.centerIn: parent
                spacing: 18
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    source: "productLogo.png"
                    width: 144
                    height: 144
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Installing Giri OS"
                    color: "#f1f5f9"
                    font.pixelSize: 28
                    font.bold: true
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "A new way to experience computing."
                    color: "#38bdf8"
                    font.pixelSize: 16
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 520
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: "Setting up your native Debian 12 desktop, graphics profiles, security policies, and core system tools."
                    color: "#94a3b8"
                    font.pixelSize: 14
                }
            }
        }
    }

    Slide {
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#060d1f" }
                GradientStop { position: 1.0; color: "#091834" }
            }
            Column {
                anchors.centerIn: parent
                spacing: 16
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    source: "productIcon.png"
                    width: 96
                    height: 96
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Fast, Clean, and Built for Everyday Hardware"
                    color: "#f1f5f9"
                    font.pixelSize: 24
                    font.bold: true
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 540
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: "Giri OS pairs native C17/C++20 desktop components with adaptive glass rendering, automatic hardware detection, and safe XRender fallback on older Intel graphics."
                    color: "#cbd5e1"
                    font.pixelSize: 14
                }
            }
        }
    }

    Slide {
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#050914" }
                GradientStop { position: 1.0; color: "#0c1b3a" }
            }
            Column {
                anchors.centerIn: parent
                spacing: 16
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    source: "productIcon.png"
                    width: 96
                    height: 96
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Privacy, Security, and Safe Updates"
                    color: "#f1f5f9"
                    font.pixelSize: 24
                    font.bold: true
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 540
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: "Live-session privileges are stripped automatically at the end of installation. Updates, account changes, and Debian release migrations are gated by Polkit authentication and snapshot recovery."
                    color: "#cbd5e1"
                    font.pixelSize: 14
                }
            }
        }
    }
}
