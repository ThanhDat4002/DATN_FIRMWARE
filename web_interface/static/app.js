(function () {
  "use strict";

  const btnRescan = document.getElementById("btn-rescan");
  const stateBadge = document.getElementById("state-badge");
  const feedbackBox = document.getElementById("feedback-box");
  const lastErrorBox = document.getElementById("last-error-box");
  const lastErrorText = document.getElementById("last-error-text");

  const currentNetworkRow = document.getElementById("current-network-row");
  const currentSsidEl = document.getElementById("current-ssid");
  const currentMetaEl = document.getElementById("current-meta");
  const currentLockEl = document.getElementById("current-lock");
  const currentSignalEl = document.getElementById("current-signal");
  const btnCurrentInfo = document.getElementById("btn-current-info");

  const myNetworksSection = document.getElementById("my-networks-section");
  const myNetworkList = document.getElementById("my-network-list");
  const networkList = document.getElementById("network-list");

  const clearConfigSection = document.getElementById("clear-config-section");
  const btnClearConfig = document.getElementById("btn-clear-config");

  // Connect / Hidden Network Modal
  const connectModal = document.getElementById("connect-modal");
  const connectModalTitle = document.getElementById("connect-modal-title");
  const connectModalSubtitle = document.getElementById("connect-modal-subtitle");
  const btnConnectCancel = document.getElementById("btn-connect-cancel");
  const btnConnectHeaderSubmit = document.getElementById("btn-connect-header-submit");
  const wifiForm = document.getElementById("wifi-form");
  const ssidInput = document.getElementById("ssid-input");
  const passwordInput = document.getElementById("password-input");
  const passwordHint = document.getElementById("password-hint");
  const btnTogglePassword = document.getElementById("btn-toggle-password");
  const btnConnect = document.getElementById("btn-connect");
  const modalErrorBox = document.getElementById("modal-error-box");

  // Info (i) Modal
  const infoModal = document.getElementById("info-modal");
  const infoModalTitle = document.getElementById("info-modal-title");
  const btnInfoClose = document.getElementById("btn-info-close");
  const detailSsid = document.getElementById("detail-ssid");
  const detailStandard = document.getElementById("detail-standard");
  const detailFrequency = document.getElementById("detail-frequency");
  const detailSpeed = document.getElementById("detail-speed");
  const detailSignal = document.getElementById("detail-signal");
  const detailSecurity = document.getElementById("detail-security");
  const detailIp = document.getElementById("detail-ip");
  const detailPasswordValue = document.getElementById("detail-password-value");
  const btnRevealSavedPassword = document.getElementById("btn-reveal-saved-password");
  const infoModalFeedback = document.getElementById("info-modal-feedback");
  const btnInfoConnect = document.getElementById("btn-info-connect");
  const btnInfoDisconnect = document.getElementById("btn-info-disconnect");

  let latestStatus = null;
  let scannedNetworks = [];
  let modalTargetNetwork = null;
  let modalHiddenMode = false;
  let infoTargetNetwork = null;
  let savedPasswordRevealed = false;
  let isSubmitting = false;

  function lockSvg() {
    return (
      '<svg viewBox="0 0 16 16" width="14" height="14" fill="currentColor" aria-label="Có mật khẩu">' +
      '<path d="M5 7V5a3 3 0 1 1 6 0v2h1a1.5 1.5 0 0 1 1.5 1.5v5A1.5 1.5 0 0 1 12 15H4a1.5 1.5 0 0 1-1.5-1.5v-5A1.5 1.5 0 0 1 4 7h1zm1.5 0h3V5a1.5 1.5 0 1 0-3 0v2z"/>' +
      "</svg>"
    );
  }

  function wifiArcSvg(level) {
    const active = "#1c1c1e";
    const muted = "#c7c7cc";
    const c1 = active;
    const c2 = level === "medium" || level === "strong" ? active : muted;
    const c3 = level === "strong" ? active : muted;
    return (
      '<svg viewBox="0 0 22 18" width="19" height="16" fill="none" aria-label="Sóng Wi-Fi">' +
      '<path d="M2 6.5C7 1.8 15 1.8 20 6.5" stroke="' + c3 + '" stroke-width="2" stroke-linecap="round"/>' +
      '<path d="M5.3 10C8.5 7 13.5 7 16.7 10" stroke="' + c2 + '" stroke-width="2" stroke-linecap="round"/>' +
      '<circle cx="11" cy="14.5" r="1.7" fill="' + c1 + '"/>' +
      "</svg>"
    );
  }

  function showMainFeedback(message, type) {
    feedbackBox.textContent = message;
    feedbackBox.className = "banner banner-" + type;
  }

  function showModalError(message) {
    modalErrorBox.textContent = message;
    modalErrorBox.classList.remove("hidden");
  }

  function hideModalError() {
    modalErrorBox.classList.add("hidden");
    modalErrorBox.textContent = "";
  }

  function showInfoFeedback(message, type) {
    infoModalFeedback.textContent = message;
    infoModalFeedback.className = "banner banner-" + type;
  }

  function hideInfoFeedback() {
    infoModalFeedback.className = "banner hidden";
    infoModalFeedback.textContent = "";
  }

  function formatBandFreq(band, freqMhz) {
    const parts = [];
    if (band) parts.push(band);
    if (freqMhz !== null && freqMhz !== undefined) parts.push(freqMhz + " MHz");
    return parts.length ? parts.join(" • ") : "—";
  }

  function formatNetworkSubline(net) {
    const items = [];
    if (net.band) items.push(net.band);
    if (net.frequency_mhz) items.push(net.frequency_mhz + " MHz");
    if (net.max_speed_mbps) items.push(net.max_speed_mbps + " Mbps");
    if (net.wifi_standard) items.push(net.wifi_standard);
    if (net.signal_dbm !== null && net.signal_dbm !== undefined) {
      items.push(net.signal_dbm + " dBm");
    }
    return items.join(" • ");
  }

  function findNetworkBySsid(ssid) {
    return scannedNetworks.find(function (n) {
      return n.ssid === ssid;
    }) || null;
  }

  function buildNetworkRow(net) {
    const li = document.createElement("li");
    li.className = "ios-row ios-row-clickable";

    const main = document.createElement("div");
    main.className = "row-main";
    main.tabIndex = 0;
    main.setAttribute("role", "button");

    const title = document.createElement("span");
    title.className = "row-title";
    title.textContent = net.ssid;

    const sub = document.createElement("span");
    sub.className = "row-sub";
    sub.textContent = formatNetworkSubline(net);

    main.appendChild(title);
    main.appendChild(sub);

    main.addEventListener("click", function () {
      openConnectModal(net, false);
    });
    main.addEventListener("keydown", function (evt) {
      if (evt.key === "Enter" || evt.key === " ") {
        evt.preventDefault();
        openConnectModal(net, false);
      }
    });

    const trailing = document.createElement("div");
    trailing.className = "row-trailing";

    if (net.secured) {
      const lock = document.createElement("span");
      lock.className = "icon-lock";
      lock.innerHTML = lockSvg();
      trailing.appendChild(lock);
    }

    const wifiIcon = document.createElement("span");
    wifiIcon.className = "icon-wifi";
    wifiIcon.innerHTML = wifiArcSvg(net.signal_level);
    trailing.appendChild(wifiIcon);

    const infoBtn = document.createElement("button");
    infoBtn.type = "button";
    infoBtn.className = "btn-info";
    infoBtn.textContent = "i";
    infoBtn.setAttribute("aria-label", "Thông tin mạng " + net.ssid);
    infoBtn.addEventListener("click", function (evt) {
      evt.stopPropagation();
      openInfoModal(net);
    });
    trailing.appendChild(infoBtn);

    li.appendChild(main);
    li.appendChild(trailing);
    return li;
  }

  function renderAllLists() {
    const connectedSsid =
      latestStatus && latestStatus.wifi && latestStatus.wifi.connected
        ? latestStatus.wifi.ssid
        : null;
    const savedSsid = latestStatus ? latestStatus.saved_ssid : null;

    // 1. Top connected row (similar to checked active Wi-Fi in iOS Settings)
    if (connectedSsid) {
      const matched = findNetworkBySsid(connectedSsid);
      const w = latestStatus.wifi;
      const metaParts = [];
      if (w.band) metaParts.push(w.band);
      if (w.frequency_mhz) metaParts.push(w.frequency_mhz + " MHz");
      if (w.link_speed_mbps) metaParts.push(w.link_speed_mbps + " Mbps");
      if (w.ip_address) metaParts.push("IP " + w.ip_address);

      currentSsidEl.textContent = connectedSsid;
      currentMetaEl.textContent = metaParts.join(" • ") || "Đã kết nối";
      currentLockEl.innerHTML = !matched || matched.secured ? lockSvg() : "";
      const lvl = matched ? matched.signal_level : "strong";
      currentSignalEl.innerHTML = wifiArcSvg(lvl);
      currentNetworkRow.classList.remove("hidden");
    } else {
      currentNetworkRow.classList.add("hidden");
    }

    // 2. "MẠNG CỦA TÔI" section for saved WiFi profile (if not currently displayed as connected)
    myNetworkList.innerHTML = "";
    const myNets = [];
    if (savedSsid && savedSsid !== connectedSsid) {
      const found = findNetworkBySsid(savedSsid);
      if (found) {
        myNets.push(found);
      } else {
        myNets.push({
          ssid: savedSsid,
          signal_dbm: null,
          signal_percent: null,
          signal_level: "medium",
          secured: Boolean(latestStatus && latestStatus.has_saved_password),
          band: "Đã lưu",
          frequency_mhz: null,
          max_speed_mbps: null,
          wifi_standard: "Cấu hình đã lưu",
          is_saved: true,
        });
      }
    }

    if (myNets.length > 0) {
      myNetworksSection.classList.remove("hidden");
      myNets.forEach(function (net) {
        myNetworkList.appendChild(buildNetworkRow(net));
      });
    } else {
      myNetworksSection.classList.add("hidden");
    }

    // 3. "MẠNG KHÁC" section + "Khác..." row at bottom (hidden network entry)
    networkList.innerHTML = "";
    const otherNets = scannedNetworks.filter(function (net) {
      return net.ssid !== connectedSsid && net.ssid !== savedSsid;
    });

    if (otherNets.length === 0 && myNets.length === 0 && !connectedSsid) {
      const empty = document.createElement("li");
      empty.className = "ios-row ios-row-muted";
      empty.textContent = "Không tìm thấy mạng Wi-Fi xung quanh.";
      networkList.appendChild(empty);
    } else {
      otherNets.forEach(function (net) {
        networkList.appendChild(buildNetworkRow(net));
      });
    }

    const otherRow = document.createElement("li");
    otherRow.className = "ios-row ios-row-clickable";
    otherRow.tabIndex = 0;
    otherRow.setAttribute("role", "button");
    otherRow.innerHTML =
      '<div class="row-main"><span class="other-row-title">Khác...</span>' +
      '<span class="row-sub">Nhập thủ công SSID cho mạng ẩn</span></div>';
    otherRow.addEventListener("click", function () {
      openConnectModal(null, true);
    });
    otherRow.addEventListener("keydown", function (evt) {
      if (evt.key === "Enter" || evt.key === " ") {
        evt.preventDefault();
        openConnectModal(null, true);
      }
    });
    networkList.appendChild(otherRow);
  }

  function openConnectModal(net, hiddenMode) {
    modalTargetNetwork = net;
    modalHiddenMode = Boolean(hiddenMode);
    hideModalError();

    passwordInput.type = "password";
    btnTogglePassword.textContent = "Hiện";
    btnTogglePassword.setAttribute("aria-pressed", "false");
    passwordInput.value = "";

    if (modalHiddenMode) {
      connectModalTitle.textContent = "Mạng khác (Mạng ẩn)";
      connectModalSubtitle.textContent = "Nhập chính xác tên mạng (SSID) và mật khẩu (nếu có).";
      ssidInput.readOnly = false;
      ssidInput.value = "";
      passwordHint.textContent = "Mật khẩu 8–63 ký tự (để trống nếu mạng mở).";
    } else {
      connectModalTitle.textContent = net.ssid;
      connectModalSubtitle.textContent = formatNetworkSubline(net) || "Nhập mật khẩu để kết nối.";
      ssidInput.readOnly = false;
      ssidInput.value = net.ssid;
      passwordHint.textContent = net.secured
        ? "Mạng có khóa yêu cầu mật khẩu từ 8 đến 63 ký tự."
        : "Mạng mở — có thể để trống mật khẩu và nhấn Kết nối.";
    }

    connectModal.classList.remove("hidden");
    if (modalHiddenMode) {
      ssidInput.focus();
    } else if (net && net.secured) {
      passwordInput.focus();
    }
  }

  function closeConnectModal() {
    if (isSubmitting) return;
    connectModal.classList.add("hidden");
  }

  function openInfoModal(net) {
    infoTargetNetwork = net;
    savedPasswordRevealed = false;
    hideInfoFeedback();

    const savedSsid = latestStatus ? latestStatus.saved_ssid : null;
    const connectedSsid =
      latestStatus && latestStatus.wifi && latestStatus.wifi.connected
        ? latestStatus.wifi.ssid
        : null;
    const isSaved = Boolean(net.is_saved || (savedSsid && savedSsid === net.ssid));
    const isConnected = Boolean(connectedSsid && connectedSsid === net.ssid);

    infoModalTitle.textContent = net.ssid;
    detailSsid.textContent = net.ssid;
    detailStandard.textContent = net.wifi_standard || "—";
    detailFrequency.textContent = formatBandFreq(net.band, net.frequency_mhz);
    detailSpeed.textContent = net.max_speed_mbps ? net.max_speed_mbps + " Mbps" : "—";
    if (net.signal_dbm !== null && net.signal_dbm !== undefined) {
      detailSignal.textContent =
        net.signal_dbm + " dBm" + (net.signal_percent !== null ? " (" + net.signal_percent + "%)" : "");
    } else {
      detailSignal.textContent = "—";
    }
    detailSecurity.textContent = net.secured ? "WPA2 / WPA3" : "Mạng mở";
    detailIp.textContent =
      isConnected && latestStatus && latestStatus.wifi && latestStatus.wifi.ip_address
        ? latestStatus.wifi.ip_address
        : "—";

    if (isSaved) {
      if (latestStatus && latestStatus.has_saved_password) {
        detailPasswordValue.textContent = "••••••••";
        btnRevealSavedPassword.textContent = "Xem";
        btnRevealSavedPassword.classList.remove("hidden");
      } else {
        detailPasswordValue.textContent = "Mạng mở (không mật khẩu)";
        btnRevealSavedPassword.classList.add("hidden");
      }
    } else {
      detailPasswordValue.textContent = "Chưa lưu trên thiết bị";
      btnRevealSavedPassword.classList.add("hidden");
    }

    // Show "Hủy kết nối" when connected or saved
    if (isConnected || isSaved) {
      btnInfoDisconnect.classList.remove("hidden");
    } else {
      btnInfoDisconnect.classList.add("hidden");
    }

    infoModal.classList.remove("hidden");
  }

  function closeInfoModal() {
    infoModal.classList.add("hidden");
    detailPasswordValue.textContent = "••••••••";
    savedPasswordRevealed = false;
  }

  async function refreshStatus() {
    try {
      const resp = await fetch("/api/status", { cache: "no-store" });
      if (!resp.ok) return;
      const data = await resp.json();
      if (!data.ok) return;
      latestStatus = data;

      stateBadge.textContent = data.state_label || data.state;
      stateBadge.className = "state-pill";
      if (data.state === "CONNECTING") stateBadge.classList.add("pill-connecting");
      if (data.state === "ERROR") stateBadge.classList.add("pill-error");

      if (data.last_error) {
        lastErrorText.textContent = data.last_error;
        lastErrorBox.classList.remove("hidden");
      } else {
        lastErrorBox.classList.add("hidden");
      }

      clearConfigSection.classList.toggle("hidden", !data.can_clear_config);
      renderAllLists();
    } catch (_err) {
      // Ignore transient errors when AP shuts down
    }
  }

  async function scanNetworks() {
    btnRescan.disabled = true;
    btnRescan.textContent = "Đang quét...";
    try {
      const resp = await fetch("/api/scan", { cache: "no-store" });
      const data = await resp.json();
      if (!resp.ok || !data.ok) {
        showMainFeedback(data.error || "Không thể quét danh sách Wi-Fi.", "error");
        scannedNetworks = [];
      } else {
        scannedNetworks = data.networks || [];
      }
      renderAllLists();
    } catch (_err) {
      showMainFeedback("Không thể liên hệ thiết bị để quét Wi-Fi.", "error");
    } finally {
      btnRescan.disabled = false;
      btnRescan.textContent = "Quét lại";
    }
  }

  function validateLocally(ssid, password, secured) {
    if (!ssid.trim()) {
      return "Vui lòng nhập hoặc chọn tên mạng WiFi (SSID).";
    }
    if (secured === true && password.length === 0) {
      return "Mạng WiFi có bảo mật yêu cầu nhập mật khẩu (8–63 ký tự).";
    }
    if (password.length > 0 && (password.length < 8 || password.length > 63)) {
      return "Mật khẩu WiFi phải có từ 8 đến 63 ký tự (hoặc để trống với mạng mở).";
    }
    return null;
  }

  async function submitConnectForm() {
    if (isSubmitting) return;

    const ssid = ssidInput.value.trim();
    const password = passwordInput.value;
    const secured =
      !modalHiddenMode && modalTargetNetwork && modalTargetNetwork.ssid === ssid
        ? modalTargetNetwork.secured
        : null;

    const localError = validateLocally(ssid, password, secured);
    if (localError) {
      showModalError(localError);
      return;
    }

    hideModalError();
    isSubmitting = true;
    btnConnect.disabled = true;
    btnConnectHeaderSubmit.disabled = true;
    btnConnectCancel.disabled = true;
    btnConnect.textContent = "Đang gửi cấu hình...";

    try {
      const resp = await fetch("/api/connect", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          ssid: ssid,
          password: password,
          hidden: modalHiddenMode,
          secured: secured,
        }),
      });
      const data = await resp.json();
      if (!resp.ok || !data.ok) {
        showModalError(data.error || "Không thể gửi cấu hình Wi-Fi.");
        isSubmitting = false;
        btnConnect.disabled = false;
        btnConnectHeaderSubmit.disabled = false;
        btnConnectCancel.disabled = false;
        btnConnect.textContent = "Kết nối WiFi";
        return;
      }

      connectModal.classList.add("hidden");
      showMainFeedback(
        data.message || "Đã nhận cấu hình. Thiết bị đang kết nối Wi-Fi...",
        "success"
      );
      stateBadge.textContent = "Đang kết nối";
      stateBadge.className = "state-pill pill-connecting";
    } catch (_err) {
      showModalError("Mất kết nối tới trang cấu hình. Vui lòng kiểm tra LED trên thiết bị.");
      isSubmitting = false;
      btnConnect.disabled = false;
      btnConnectHeaderSubmit.disabled = false;
      btnConnectCancel.disabled = false;
      btnConnect.textContent = "Kết nối WiFi";
    }
  }

  wifiForm.addEventListener("submit", function (evt) {
    evt.preventDefault();
    submitConnectForm();
  });

  btnConnectHeaderSubmit.addEventListener("click", submitConnectForm);
  btnConnectCancel.addEventListener("click", closeConnectModal);

  connectModal.addEventListener("click", function (evt) {
    if (evt.target === connectModal) closeConnectModal();
  });

  btnTogglePassword.addEventListener("click", function () {
    const showing = passwordInput.type === "text";
    passwordInput.type = showing ? "password" : "text";
    btnTogglePassword.textContent = showing ? "Hiện" : "Ẩn";
    btnTogglePassword.setAttribute("aria-pressed", String(!showing));
  });

  btnInfoClose.addEventListener("click", closeInfoModal);
  infoModal.addEventListener("click", function (evt) {
    if (evt.target === infoModal) closeInfoModal();
  });

  btnCurrentInfo.addEventListener("click", function () {
    if (!latestStatus || !latestStatus.wifi || !latestStatus.wifi.ssid) return;
    const w = latestStatus.wifi;
    const found = findNetworkBySsid(w.ssid);
    openInfoModal(
      found || {
        ssid: w.ssid,
        signal_dbm: w.signal_dbm,
        signal_percent: w.signal_percent,
        signal_level: "strong",
        secured: Boolean(latestStatus.has_saved_password),
        band: w.band || "—",
        frequency_mhz: w.frequency_mhz,
        max_speed_mbps: w.link_speed_mbps,
        wifi_standard: "WiFi 6",
        is_saved: latestStatus.saved_ssid === w.ssid,
      }
    );
  });

  btnRevealSavedPassword.addEventListener("click", async function () {
    if (savedPasswordRevealed) {
      detailPasswordValue.textContent = "••••••••";
      btnRevealSavedPassword.textContent = "Xem";
      savedPasswordRevealed = false;
      return;
    }

    btnRevealSavedPassword.disabled = true;
    try {
      const resp = await fetch("/api/saved-password", { cache: "no-store" });
      const data = await resp.json();
      if (!resp.ok || !data.ok) {
        showInfoFeedback(data.error || "Không thể đọc mật khẩu đã lưu.", "error");
        return;
      }
      detailPasswordValue.textContent = data.password || "(Mạng mở)";
      btnRevealSavedPassword.textContent = "Ẩn";
      savedPasswordRevealed = true;
      hideInfoFeedback();
    } catch (_err) {
      showInfoFeedback("Không thể kết nối thiết bị để xem mật khẩu.", "error");
    } finally {
      btnRevealSavedPassword.disabled = false;
    }
  });

  btnInfoConnect.addEventListener("click", function () {
    const target = infoTargetNetwork;
    closeInfoModal();
    if (target) {
      openConnectModal(target, false);
    }
  });

  btnInfoDisconnect.addEventListener("click", async function () {
    btnInfoDisconnect.disabled = true;
    try {
      const resp = await fetch("/api/disconnect", { method: "POST" });
      const data = await resp.json();
      if (!resp.ok || !data.ok) {
        showInfoFeedback(data.error || "Không thể hủy kết nối.", "error");
        return;
      }
      closeInfoModal();
      showMainFeedback(data.message || "Đã hủy kết nối Wi-Fi hiện tại.", "info");
      await refreshStatus();
      await scanNetworks();
    } catch (_err) {
      showInfoFeedback("Không thể gửi yêu cầu hủy kết nối.", "error");
    } finally {
      btnInfoDisconnect.disabled = false;
    }
  });

  btnRescan.addEventListener("click", async function () {
    await refreshStatus();
    await scanNetworks();
  });

  btnClearConfig.addEventListener("click", async function () {
    btnClearConfig.disabled = true;
    try {
      const resp = await fetch("/api/clear-config", { method: "POST" });
      const data = await resp.json();
      showMainFeedback(
        data.message || data.error || "Đã xử lý yêu cầu xóa cấu hình.",
        resp.ok && data.ok ? "success" : "info"
      );
      await refreshStatus();
      await scanNetworks();
    } catch (_err) {
      showMainFeedback("Không thể gửi yêu cầu xóa cấu hình.", "error");
    } finally {
      btnClearConfig.disabled = false;
    }
  });

  (async function init() {
    await refreshStatus();
    await scanNetworks();
  })();
})();
