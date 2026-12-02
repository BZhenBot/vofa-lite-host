(() => {
  "use strict";

  // SRT firmware known channel definitions (matching robot_cmd.c)
  const SRT_COMMON = [
    "dt_s", "vx_m_s", "vy_m_s", "wz_deg_s", "pitch_deg", "roll_deg", "yaw_deg"
  ];
  const SRT_BALANCE = [
    ...SRT_COMMON,
    "left_leg_length_m", "right_leg_length_m",
    "left_support_force_n", "right_support_force_n"
  ];
  const SRT_BICYCLE = [
    ...SRT_COMMON,
    "left_steer_deg", "right_steer_deg",
    "left_arm_angle_deg", "right_arm_angle_deg",
    "left_arm_force_n", "right_arm_force_n"
  ];
  const SRT_TRACE = [
    "debug.marker", "debug.phase", "debug.executed_mode", "debug.feedback_mode",
    "debug.bicycle_action", "debug.settled_s",
    "debug.left_leg_target_m", "debug.right_leg_target_m",
    "debug.left_leg_actual_m", "debug.right_leg_actual_m",
    "debug.left_steer_deg", "debug.right_steer_deg",
    "debug.left_hip_error_deg", "debug.right_hip_error_deg",
    "debug.left_hip_rate_deg_s", "debug.right_hip_rate_deg_s",
    "debug.left_support_force_n", "debug.right_support_force_n",
    "debug.aux_target_deg", "debug.aux_reference_deg", "debug.aux_measure_deg",
    "debug.aux_velocity_deg_s", "debug.aux_torque_cmd_nm", "debug.aux_torque_fb_nm",
    "debug.aux_contact", "debug.aux_feedforward_nm", "debug.aux_enabled",
    "debug.aux_feedback_valid", "debug.feedback_valid", "debug.hip_entry_valid",
    "debug.slip_target_v_m_s", "debug.slip_dist_m", "debug.slip_lqr_s_error_m",
    "debug.slip_dist_reset_count", "debug.slip_position_weight", "debug.slip_level",
    "debug.slip_valid", "debug.slip_suspect", "debug.slip_wheel_rejected",
    "debug.slip_slipping", "debug.slip_airborne", "debug.slip_side_mismatch_m_s",
    "debug.slip_left_residual_m_s", "debug.slip_right_residual_m_s",
    "debug.left_wheel_torque_nm", "debug.right_wheel_torque_nm",
    "debug.left_hip_torque_nm", "debug.right_hip_torque_nm"
  ];

  // DOM references
  const $ = (id) => document.getElementById(id);
  const el = {
    connBadge: $("connBadge"),
    connBadgeText: $("connBadgeText"),
    recBadge: $("recBadge"),
    recBadgeText: $("recBadgeText"),
    pollRate: $("pollRate"),
    themeToggle: $("themeToggle"),
    toastBanner: $("toastBanner"),
    toastText: $("toastText"),
    toastClose: $("toastClose"),

    portSelect: $("portSelect"),
    refreshPortsBtn: $("refreshPortsBtn"),
    portManual: $("portManual"),
    protocolSelect: $("protocolSelect"),
    baudSelect: $("baudSelect"),
    customBaudWrap: $("customBaudWrap"),
    customBaudInput: $("customBaudInput"),
    connectBtn: $("connectBtn"),

    saveDirInput: $("saveDirInput"),
    pickFolderBtn: $("pickFolderBtn"),
    saveDirBtn: $("saveDirBtn"),
    saveDirHint: $("saveDirHint"),
    prefixInput: $("prefixInput"),
    customNameInput: $("customNameInput"),
    filenamePreview: $("filenamePreview"),
    recStatsBox: $("recStatsBox"),
    recFrames: $("recFrames"),
    recBytes: $("recBytes"),
    recElapsed: $("recElapsed"),
    recordBtn: $("recordBtn"),

    kpiFps: $("kpiFps"),
    kpiBps: $("kpiBps"),
    kpiProto: $("kpiProto"),
    kpiTotalFrames: $("kpiTotalFrames"),
    kpiBadFrames: $("kpiBadFrames"),
    kpiChannels: $("kpiChannels"),
    kpiElapsed: $("kpiElapsed"),
    kpiTimeLocal: $("kpiTimeLocal"),

    presetSelect: $("presetSelect"),
    channelSearch: $("channelSearch"),
    pinnedOnlyToggle: $("pinnedOnlyToggle"),
    pinnedCount: $("pinnedCount"),
    ecoModeToggle: $("ecoModeToggle"),
    ecoBanner: $("ecoBanner"),
    emptyChannels: $("emptyChannels"),
    channelGrid: $("channelGrid"),
  };

  // Local UI state
  const state = {
    connected: false,
    recording: false,
    channelCount: 0,
    lastValues: [],
    pinned: new Set(JSON.parse(localStorage.getItem("vofa_lite_pinned") || "[]")),
    pollTimer: null,
    pollMs: 200,
    inFlight: false,
    lastErrorShown: "",
    cardNodes: [], // cached DOM nodes to avoid innerHTML thrashing
    previewTimer: null,
  };

  // Helpers
  async function api(path, options = {}) {
    const resp = await fetch(path, {
      headers: { "Content-Type": "application/json" },
      cache: "no-store",
      ...options,
    });
    let data = null;
    try {
      data = await resp.json();
    } catch {
      throw new Error(`HTTP ${resp.status}`);
    }
    if (!resp.ok && (!data || data.ok !== false)) {
      throw new Error((data && data.error) || `HTTP ${resp.status}`);
    }
    return data;
  }

  function showToast(msg, kind = "info") {
    el.toastText.textContent = msg;
    el.toastBanner.className = "toast";
    if (kind === "error") el.toastBanner.classList.add("is-error");
    if (kind === "success") el.toastBanner.classList.add("is-success");
  }

  function hideToast() {
    el.toastBanner.classList.add("hidden");
  }

  function formatBytes(bytes) {
    if (!Number.isFinite(bytes) || bytes < 0) return "0 B";
    if (bytes < 1024) return `${Math.round(bytes)} B`;
    if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
    if (bytes < 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
    return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`;
  }

  function formatValue(v) {
    if (v === null || v === undefined || !Number.isFinite(v)) return "NaN";
    const abs = Math.abs(v);
    if (abs !== 0 && (abs >= 1e6 || abs < 1e-4)) return v.toExponential(3);
    return v.toFixed(4);
  }

  function resolveChannelNames(count) {
    const preset = el.presetSelect.value;
    let base = [];
    if (preset === "srt_balance") {
      base = [...SRT_BALANCE, ...SRT_TRACE];
    } else if (preset === "srt_bicycle") {
      base = [...SRT_BICYCLE, ...SRT_TRACE];
    } else if (preset === "auto") {
      if (count === 11 || count === 41 || count === 59) {
        base = [...SRT_BALANCE, ...SRT_TRACE];
      } else if (count === 13 || count === 43 || count === 61) {
        base = [...SRT_BICYCLE, ...SRT_TRACE];
      }
    }
    const names = [];
    for (let i = 0; i < count; i++) {
      names.push(base[i] || `ch${i}`);
    }
    return names;
  }

  function getSelectedPort() {
    const manual = el.portManual.value.trim();
    return manual || el.portSelect.value;
  }

  function getSelectedBaud() {
    if (el.baudSelect.value === "custom") {
      const n = parseInt(el.customBaudInput.value, 10);
      return Number.isFinite(n) && n > 0 ? n : 921600;
    }
    return parseInt(el.baudSelect.value, 10) || 921600;
  }

  function setBaudControl(baud) {
    const str = String(baud || 921600);
    const hasOpt = Array.from(el.baudSelect.options).some((o) => o.value === str);
    if (hasOpt) {
      el.baudSelect.value = str;
      el.customBaudWrap.classList.add("hidden");
    } else {
      el.baudSelect.value = "custom";
      el.customBaudInput.value = str;
      el.customBaudWrap.classList.remove("hidden");
    }
  }

  // Theme
  function applyTheme(theme) {
    document.documentElement.setAttribute("data-theme", theme);
    el.themeToggle.textContent = theme === "dark" ? "浅色" : "深色";
    localStorage.setItem("vofa_lite_theme", theme);
  }

  // Ports & Config
  async function loadPorts(preferredPort = "") {
    try {
      const data = await api("/api/ports");
      const ports = (data && data.ports) || [];
      const current = preferredPort || el.portSelect.value;
      el.portSelect.innerHTML = "";
      for (const p of ports) {
        const opt = document.createElement("option");
        opt.value = p.device;
        opt.textContent = p.description ? `${p.device} · ${p.description}` : p.device;
        el.portSelect.appendChild(opt);
      }
      if (current && Array.from(el.portSelect.options).some((o) => o.value === current)) {
        el.portSelect.value = current;
      }
    } catch (err) {
      showToast(`刷新串口失败：${err.message}`, "error");
    }
  }

  async function loadConfig() {
    try {
      const data = await api("/api/config");
      const cfg = (data && data.config) || {};
      if (cfg.save_dir) el.saveDirInput.value = cfg.save_dir;
      if (cfg.protocol) el.protocolSelect.value = cfg.protocol;
      if (cfg.baudrate) setBaudControl(cfg.baudrate);
      if (cfg.filename_prefix !== undefined) el.prefixInput.value = cfg.filename_prefix;
      if (cfg.channel_preset) el.presetSelect.value = cfg.channel_preset;
      await loadPorts(cfg.port || "DEMO");
      if (cfg.port && !Array.from(el.portSelect.options).some((o) => o.value === cfg.port)) {
        el.portManual.value = cfg.port;
      }
      await refreshFilenamePreview();
    } catch (err) {
      showToast(`加载配置失败：${err.message}`, "error");
    }
  }

  async function saveConfigPartial(partial, silent = false) {
    try {
      const data = await api("/api/config", {
        method: "POST",
        body: JSON.stringify(partial),
      });
      if (!data.ok) {
        showToast(data.error || "保存配置失败", "error");
        return false;
      }
      if (!silent) {
        el.saveDirHint.textContent = "已保存默认设置";
        setTimeout(() => { el.saveDirHint.textContent = ""; }, 2500);
      }
      return true;
    } catch (err) {
      showToast(`保存配置失败：${err.message}`, "error");
      return false;
    }
  }

  async function refreshFilenamePreview() {
    const params = new URLSearchParams();
    const saveDir = el.saveDirInput.value.trim();
    const prefix = el.prefixInput.value.trim();
    const customName = el.customNameInput.value.trim();
    if (saveDir) params.set("save_dir", saveDir);
    if (prefix) params.set("prefix", prefix);
    if (customName) params.set("custom_name", customName);
    try {
      const data = await api(`/api/preview-filename?${params.toString()}`);
      if (data && data.ok) {
        el.filenamePreview.textContent = data.full_path || data.filename || "—";
      }
    } catch {
      // Ignore transient preview errors while typing
    }
  }

  function schedulePreviewRefresh() {
    clearTimeout(state.previewTimer);
    state.previewTimer = setTimeout(refreshFilenamePreview, 250);
  }

  // Channel Grid (zero-thrash DOM patching)
  function savePinned() {
    localStorage.setItem("vofa_lite_pinned", JSON.stringify(Array.from(state.pinned)));
    el.pinnedCount.textContent = String(state.pinned.size);
  }

  function rebuildChannelGrid(count) {
    state.channelCount = count;
    state.cardNodes = [];
    el.channelGrid.innerHTML = "";

    const names = resolveChannelNames(count);
    const frag = document.createDocumentFragment();

    for (let i = 0; i < count; i++) {
      const card = document.createElement("div");
      card.className = "ch-card";
      card.dataset.index = String(i);

      const head = document.createElement("div");
      head.className = "ch-head";

      const idx = document.createElement("span");
      idx.className = "ch-idx";
      idx.textContent = `CH${i}`;

      const pinBtn = document.createElement("button");
      pinBtn.type = "button";
      pinBtn.className = "ch-pin";
      pinBtn.title = "置顶/取消置顶该通道";
      pinBtn.textContent = state.pinned.has(i) ? "★" : "☆";
      pinBtn.addEventListener("click", () => {
        if (state.pinned.has(i)) state.pinned.delete(i);
        else state.pinned.add(i);
        savePinned();
        applyChannelLayoutAndFilter();
      });

      head.append(idx, pinBtn);

      const nameEl = document.createElement("div");
      nameEl.className = "ch-name";
      nameEl.textContent = names[i];
      nameEl.title = names[i];

      const valEl = document.createElement("div");
      valEl.className = "ch-val";
      valEl.textContent = "—";

      card.append(head, nameEl, valEl);
      frag.appendChild(card);
      state.cardNodes.push({ index: i, card, pinBtn, nameEl, valEl });
    }

    el.channelGrid.appendChild(frag);
    applyChannelLayoutAndFilter();
  }

  function applyChannelLabels() {
    const names = resolveChannelNames(state.channelCount);
    for (const node of state.cardNodes) {
      const label = names[node.index] || `ch${node.index}`;
      node.nameEl.textContent = label;
      node.nameEl.title = label;
    }
    applyChannelLayoutAndFilter();
  }

  function applyChannelLayoutAndFilter() {
    const eco = el.ecoModeToggle.checked;
    const pinnedOnly = el.pinnedOnlyToggle.checked;
    const query = el.channelSearch.value.trim().toLowerCase();

    el.ecoBanner.classList.toggle("hidden", !eco);
    el.channelGrid.classList.toggle("hidden", eco || state.channelCount === 0);
    el.emptyChannels.classList.toggle("hidden", eco || state.channelCount > 0);

    if (eco || state.channelCount === 0) return;

    for (const node of state.cardNodes) {
      const isPinned = state.pinned.has(node.index);
      node.card.classList.toggle("is-pinned", isPinned);
      node.pinBtn.textContent = isPinned ? "★" : "☆";
      node.card.style.order = isPinned ? String(node.index - 1000) : String(node.index);

      const label = node.nameEl.textContent.toLowerCase();
      const idxText = `ch${node.index}`;
      const matchQuery = !query || label.includes(query) || idxText.includes(query) || String(node.index) === query;
      const visible = matchQuery && (!pinnedOnly || isPinned);
      node.card.classList.toggle("hidden", !visible);
    }
  }

  function updateChannelValues(values) {
    if (!Array.isArray(values)) return;
    state.lastValues = values;
    if (values.length !== state.channelCount) {
      rebuildChannelGrid(values.length);
    }
    if (el.ecoModeToggle.checked) return;

    for (let i = 0; i < values.length; i++) {
      const node = state.cardNodes[i];
      if (!node) continue;
      const v = values[i];
      const text = formatValue(v);
      if (node.valEl.textContent !== text) {
        node.valEl.textContent = text;
        node.valEl.classList.toggle("is-null", text === "NaN");
      }
    }
  }

  // Polling / State Sync
  function applyState(s) {
    state.connected = Boolean(s.connected);
    state.recording = Boolean(s.recording);

    // Header badges
    el.connBadge.className = "status-pill " + (state.connected ? "is-connected" : "is-idle");
    el.connBadgeText.textContent = state.connected
      ? `已连接 · ${s.port} (${(s.stats?.fps || 0).toFixed(1)} Hz)`
      : "未连接";

    el.recBadge.classList.toggle("hidden", !state.recording);
    if (state.recording) {
      const baseName = (s.record_file || "").split(/[\\/]/).pop() || "CSV";
      el.recBadgeText.textContent = `录制中 · ${baseName}`;
    }

    // Buttons
    el.connectBtn.textContent = state.connected ? "断开连接" : "连接设备";
    el.connectBtn.classList.toggle("is-active", state.connected);

    el.recordBtn.textContent = state.recording ? "停止录制并保存" : "开始录制 CSV";
    el.recordBtn.classList.toggle("is-recording", state.recording);
    el.recStatsBox.classList.toggle("hidden", !state.recording);

    // Disable serial fields while connected
    el.portSelect.disabled = state.connected;
    el.portManual.disabled = state.connected;
    el.protocolSelect.disabled = state.connected;
    el.baudSelect.disabled = state.connected;
    el.customBaudInput.disabled = state.connected;

    // Disable save inputs while recording
    el.saveDirInput.disabled = state.recording;
    el.pickFolderBtn.disabled = state.recording;
    el.prefixInput.disabled = state.recording;
    el.customNameInput.disabled = state.recording;

    if (state.recording) {
      el.recFrames.textContent = String(s.record_frames || 0);
      el.recBytes.textContent = formatBytes(s.record_bytes || 0);
      el.recElapsed.textContent = `${(s.record_elapsed_s || 0).toFixed(1)} s`;
    }

    // KPIs
    const stats = s.stats || {};
    el.kpiFps.textContent = (stats.fps || 0).toFixed(1);
    el.kpiBps.textContent = `${formatBytes(stats.bytes_per_sec || 0)}/s`;
    el.kpiProto.textContent = (s.protocol || el.protocolSelect.value) === "firewater"
      ? "VOFA FireWater"
      : "VOFA JustFloat";
    el.kpiTotalFrames.textContent = String(stats.total_frames || 0);
    el.kpiBadFrames.textContent = String(stats.bad_frames || 0);
    el.kpiBadFrames.classList.toggle("has-errors", (stats.bad_frames || 0) > 0);
    el.kpiChannels.textContent = String(stats.channel_count || 0);
    el.kpiElapsed.textContent = `${(stats.elapsed_s || 0).toFixed(1)}s`;
    el.kpiTimeLocal.textContent = (s.latest && s.latest.time_local) || "--:--:--.---";

    // Channel values
    if (s.latest && Array.isArray(s.latest.values)) {
      updateChannelValues(s.latest.values);
    }

    // Backend error
    if (s.last_error && s.last_error !== state.lastErrorShown) {
      state.lastErrorShown = s.last_error;
      showToast(s.last_error, "error");
    } else if (!s.last_error) {
      state.lastErrorShown = "";
    }
  }

  async function pollOnce() {
    if (state.inFlight) return;
    state.inFlight = true;
    try {
      const data = await api("/api/state");
      if (data && data.ok) {
        applyState(data);
      }
    } catch {
      el.connBadge.className = "status-pill is-idle";
      el.connBadgeText.textContent = "后端离线";
    } finally {
      state.inFlight = false;
    }
  }

  function startPolling(ms) {
    clearInterval(state.pollTimer);
    state.pollMs = ms;
    if (ms > 0) {
      pollOnce();
      state.pollTimer = setInterval(pollOnce, ms);
    }
  }

  // Event bindings
  el.toastClose.addEventListener("click", hideToast);

  el.themeToggle.addEventListener("click", () => {
    const next = document.documentElement.getAttribute("data-theme") === "dark" ? "light" : "dark";
    applyTheme(next);
  });

  el.pollRate.addEventListener("change", () => {
    startPolling(parseInt(el.pollRate.value, 10) || 0);
  });

  el.refreshPortsBtn.addEventListener("click", () => loadPorts());

  el.baudSelect.addEventListener("change", () => {
    el.customBaudWrap.classList.toggle("hidden", el.baudSelect.value !== "custom");
  });

  el.connectBtn.addEventListener("click", async () => {
    el.connectBtn.disabled = true;
    try {
      if (state.connected) {
        await api("/api/disconnect", { method: "POST", body: "{}" });
        showToast("已断开串口连接", "info");
      } else {
        const port = getSelectedPort();
        if (!port) {
          showToast("请先选择或输入串口设备路径", "error");
          return;
        }
        const payload = {
          port,
          baudrate: getSelectedBaud(),
          protocol: el.protocolSelect.value,
        };
        const res = await api("/api/connect", {
          method: "POST",
          body: JSON.stringify(payload),
        });
        if (!res.ok) {
          showToast(res.error || "连接失败", "error");
        } else {
          showToast(`已连接 ${port} (${payload.protocol}, ${payload.baudrate})`, "success");
        }
      }
      await pollOnce();
    } catch (err) {
      showToast(`操作失败：${err.message}`, "error");
    } finally {
      el.connectBtn.disabled = false;
    }
  });

  el.pickFolderBtn.addEventListener("click", async () => {
    el.pickFolderBtn.disabled = true;
    try {
      const res = await api("/api/dialog/select-folder", { method: "POST", body: "{}" });
      if (res.ok && res.path) {
        el.saveDirInput.value = res.path;
        await saveConfigPartial({ save_dir: res.path });
        await refreshFilenamePreview();
        showToast(`默认保存目录已更新为：${res.path}`, "success");
      } else if (res.error) {
        showToast(res.error, "info");
      }
    } catch (err) {
      showToast(`无法打开系统文件夹弹窗：${err.message}`, "error");
    } finally {
      el.pickFolderBtn.disabled = false;
    }
  });

  el.saveDirBtn.addEventListener("click", async () => {
    const saveDir = el.saveDirInput.value.trim();
    if (!saveDir) {
      showToast("请输入有效的保存文件夹路径", "error");
      return;
    }
    const ok = await saveConfigPartial({
      save_dir: saveDir,
      filename_prefix: el.prefixInput.value.trim(),
    });
    if (ok) await refreshFilenamePreview();
  });

  el.saveDirInput.addEventListener("input", schedulePreviewRefresh);
  el.prefixInput.addEventListener("input", schedulePreviewRefresh);
  el.customNameInput.addEventListener("input", schedulePreviewRefresh);

  el.recordBtn.addEventListener("click", async () => {
    el.recordBtn.disabled = true;
    try {
      if (state.recording) {
        const res = await api("/api/record/stop", { method: "POST", body: "{}" });
        if (res.ok) {
          showToast(
            `录制已保存：${res.file_path}（${res.frames_written} 帧，${formatBytes(res.bytes_written)}）`,
            "success"
          );
          await refreshFilenamePreview();
        } else {
          showToast(res.error || "停止录制失败", "error");
        }
      } else {
        const saveDir = el.saveDirInput.value.trim();
        if (!saveDir) {
          showToast("请先选择或输入默认保存文件夹", "error");
          return;
        }
        const payload = {
          save_dir: saveDir,
          prefix: el.prefixInput.value.trim(),
          custom_name: el.customNameInput.value.trim(),
          channel_names: state.channelCount > 0 ? resolveChannelNames(state.channelCount) : [],
        };
        const res = await api("/api/record/start", {
          method: "POST",
          body: JSON.stringify(payload),
        });
        if (res.ok) {
          showToast(`开始流式录制 → ${res.file_path}`, "success");
          el.filenamePreview.textContent = res.file_path;
        } else {
          showToast(res.error || "开始录制失败", "error");
        }
      }
      await pollOnce();
    } catch (err) {
      showToast(`录制操作失败：${err.message}`, "error");
    } finally {
      el.recordBtn.disabled = false;
    }
  });

  el.presetSelect.addEventListener("change", () => {
    applyChannelLabels();
    saveConfigPartial({ channel_preset: el.presetSelect.value }, true);
  });
  el.channelSearch.addEventListener("input", applyChannelLayoutAndFilter);
  el.pinnedOnlyToggle.addEventListener("change", applyChannelLayoutAndFilter);
  el.ecoModeToggle.addEventListener("change", applyChannelLayoutAndFilter);

  // Init
  applyTheme(localStorage.getItem("vofa_lite_theme") || "dark");
  el.pinnedCount.textContent = String(state.pinned.size);
  loadConfig().then(() => {
    startPolling(parseInt(el.pollRate.value, 10) || 200);
  });
})();
