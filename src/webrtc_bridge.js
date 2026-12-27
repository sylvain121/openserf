mergeInto(LibraryManager.library, {
  $FREESERF_WEBRTC__postset: 'globalThis.__freeserfWebrtc = globalThis.__freeserfWebrtc || null;',
  $FREESERF_WEBRTC: {},

  freeserf_webrtc_supported__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_supported: function() {
    return (typeof RTCPeerConnection !== 'undefined') ? 1 : 0;
  },

  freeserf_webrtc_init__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_init: function() {
    var S = globalThis.__freeserfWebrtc;
    if (!S) {
      S = {
        peers: new Map(),
        iceServers: [],
        events: [],
        current: null,
        totalBytes: 0,
        maxEvents: 2048,
        maxBytes: 8 * 1024 * 1024,
        maxMessageBytes: 128 * 1024,
        dead: false
      };
      globalThis.__freeserfWebrtc = S;
    } else {
      S.dead = false;
    }
    if (!S.pushEvent) {
      S.pushEvent = function(type, handle, code, dataU8) {
        if (!S || S.dead) return;
        var len = dataU8 ? dataU8.length : 0;
        if (S.events.length >= S.maxEvents ||
            (S.totalBytes + len) > S.maxBytes) {
          /* Close all peers and push a single error event without looping. */
          S.dead = true;
          try {
            S.peers.forEach(function(rec) {
              try { rec.closed = true; } catch (e) {}
              try { if (rec.dc) rec.dc.close(); } catch (e2) {}
              try { if (rec.pc) rec.pc.close(); } catch (e3) {}
            });
          } catch (e4) {}
          S.peers.clear();
          S.events = [];
          S.totalBytes = 0;
          var msg = new TextEncoder().encode('webrtc event queue overflow');
          S.events.push({ type: 6, handle: 0, code: 0, data: msg });
          S.totalBytes = msg.length;
          return;
        }
        S.events.push({ type: type, handle: handle, code: code,
                        data: dataU8 || null });
        S.totalBytes += len;
      };
    }
    if (!S.forceClose) {
      S.forceClose = function(handle, reason) {
        if (!S || !S.peers.has(handle)) return;
        var rec = S.peers.get(handle);
        S.peers.delete(handle);
        if (!rec) return;
        rec.closed = true;
        try { if (rec.dc) rec.dc.close(); } catch (e) {}
        try { if (rec.pc) rec.pc.close(); } catch (e2) {}
      };
    }
    return 1;
  },

  freeserf_webrtc_shutdown__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_shutdown: function() {
    var S = globalThis.__freeserfWebrtc;
    if (!S) return;
    S.peers.forEach(function(rec) {
      try { rec.closed = true; } catch (e) {}
      try { if (rec.dc) rec.dc.close(); } catch (e) {}
      try { if (rec.pc) rec.pc.close(); } catch (e) {}
    });
    S.peers.clear();
    S.iceServers = [];
    S.events = [];
    S.current = null;
    S.totalBytes = 0;
    S.dead = false;
  },

  freeserf_webrtc_clear_ice_servers__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_clear_ice_servers: function() {
    var S = globalThis.__freeserfWebrtc;
    if (!S) return;
    S.iceServers = [];
  },

  freeserf_webrtc_add_ice_server__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_add_ice_server: function(urlPtr, userPtr, credPtr) {
    var S = globalThis.__freeserfWebrtc;
    if (!S) return;
    var url = UTF8ToString(urlPtr);
    if (!url) return;
    var server = { urls: url };
    var user = UTF8ToString(userPtr);
    var cred = UTF8ToString(credPtr);
    if (user) server.username = user;
    if (cred) server.credential = cred;
    S.iceServers.push(server);
  },

  freeserf_webrtc_create_peer__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_create_peer: function(handle, isHost) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || S.dead) return 0;
    if (S.peers.has(handle)) return 0;
    try {
      var pc = new RTCPeerConnection({ iceServers: S.iceServers.slice() });
      var rec = {
        pc: pc,
        dc: null,
        pendingCandidates: [],
        chain: Promise.resolve(),
        closed: false
      };
      S.peers.set(handle, rec);

      pc.onicecandidate = function(ev) {
        if (!S.peers.has(handle)) return;
        var r = S.peers.get(handle);
        if (!r || r.closed) return;
        if (ev && ev.candidate) {
          var c = ev.candidate;
          var obj = {
            candidate: c.candidate,
            sdpMid: c.sdpMid,
            sdpMLineIndex: c.sdpMLineIndex,
            usernameFragment: c.usernameFragment
          };
          S.pushEvent(2, handle, 0,
            new TextEncoder().encode(JSON.stringify(obj)));
        }
      };

      pc.onconnectionstatechange = function() {
        if (!S.peers.has(handle)) return;
        var r = S.peers.get(handle);
        if (!r || r.closed) return;
        var st = pc.connectionState;
        var code = 0;
        if (st === 'new') code = 0;
        else if (st === 'connecting') code = 1;
        else if (st === 'connected') code = 2;
        else if (st === 'disconnected') code = 3;
        else if (st === 'failed') code = 4;
        else if (st === 'closed') code = 5;
        else code = -1;
        S.pushEvent(7, handle, code, null);
      };

      var setupDc = function(rec2) {
        var dc = rec2.dc;
        if (!dc) return;
        dc.binaryType = 'arraybuffer';
        dc.onopen = function() {
          if (!S.peers.has(handle)) return;
          var r = S.peers.get(handle);
          if (!r || r.closed) return;
          S.pushEvent(3, handle, 0, null);
        };
        dc.onclose = function() {
          if (!S.peers.has(handle)) return;
          var r = S.peers.get(handle);
          if (!r || r.closed) return;
          S.pushEvent(4, handle, 0, null);
        };
        dc.onerror = function() {
          if (!S.peers.has(handle)) return;
          var r = S.peers.get(handle);
          if (!r || r.closed) return;
          S.pushEvent(6, handle, 0,
            new TextEncoder().encode('datachannel error'));
        };
        dc.onmessage = function(ev) {
          if (!S.peers.has(handle)) return;
          var r = S.peers.get(handle);
          if (!r || r.closed) return;
          if (!(ev.data instanceof ArrayBuffer)) {
            S.pushEvent(6, handle, 0,
              new TextEncoder().encode('unexpected non-binary message'));
            S.forceClose(handle,
              'unexpected non-binary message');
            return;
          }
          var u8 = new Uint8Array(ev.data);
          if (u8.length > S.maxMessageBytes) {
            S.pushEvent(6, handle, 0,
              new TextEncoder().encode('incoming message too large'));
            S.forceClose(handle,
              'incoming message too large');
            return;
          }
          var copy = new Uint8Array(u8.length);
          copy.set(u8);
          S.pushEvent(5, handle, 0, copy);
        };
      };

      if (isHost) {
        rec.dc = pc.createDataChannel('freeserf', { ordered: true });
        setupDc(rec);
      } else {
        pc.ondatachannel = function(ev) {
          if (!S.peers.has(handle)) return;
          var r = S.peers.get(handle);
          if (!r || r.closed) return;
          r.dc = ev.channel;
          setupDc(r);
        };
      }
      return 1;
    } catch (e) {
      try { S.peers.delete(handle); } catch (e2) {}
      return 0;
    }
  },

  freeserf_webrtc_create_offer__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_create_offer: function(handle) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || S.dead || !S.peers.has(handle)) return 0;
    var rec = S.peers.get(handle);
    if (!rec || rec.closed) return 0;
    rec.chain = rec.chain.then(function() {
      if (rec.closed || !S.peers.has(handle)) return;
      return rec.pc.createOffer().then(function(offer) {
        if (rec.closed || !S.peers.has(handle)) return;
        return rec.pc.setLocalDescription(offer).then(function() {
          if (rec.closed || !S.peers.has(handle)) return;
          var sdp = rec.pc.localDescription ? rec.pc.localDescription.sdp : '';
          S.pushEvent(1, handle, 1,
            new TextEncoder().encode(sdp || ''));
        });
      });
    }).catch(function(err) {
      if (!S.peers.has(handle)) return;
      var msg = 'createOffer failed: ' + (err && err.message ? err.message : String(err));
      S.pushEvent(6, handle, 0, new TextEncoder().encode(msg));
    });
    return 1;
  },

  freeserf_webrtc_create_answer__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_create_answer: function(handle) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || S.dead || !S.peers.has(handle)) return 0;
    var rec = S.peers.get(handle);
    if (!rec || rec.closed) return 0;
    rec.chain = rec.chain.then(function() {
      if (rec.closed || !S.peers.has(handle)) return;
      return rec.pc.createAnswer().then(function(answer) {
        if (rec.closed || !S.peers.has(handle)) return;
        return rec.pc.setLocalDescription(answer).then(function() {
          if (rec.closed || !S.peers.has(handle)) return;
          var sdp = rec.pc.localDescription ? rec.pc.localDescription.sdp : '';
          S.pushEvent(1, handle, 2,
            new TextEncoder().encode(sdp || ''));
        });
      });
    }).catch(function(err) {
      if (!S.peers.has(handle)) return;
      var msg = 'createAnswer failed: ' + (err && err.message ? err.message : String(err));
      S.pushEvent(6, handle, 0, new TextEncoder().encode(msg));
    });
    return 1;
  },

  freeserf_webrtc_set_remote_description__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_set_remote_description: function(handle, isOffer, sdpPtr) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || S.dead || !S.peers.has(handle)) return 0;
    var rec = S.peers.get(handle);
    if (!rec || rec.closed) return 0;
    var sdp = UTF8ToString(sdpPtr);
    var desc = { type: isOffer ? 'offer' : 'answer', sdp: sdp };
    rec.chain = rec.chain.then(function() {
      if (rec.closed || !S.peers.has(handle)) return;
      return rec.pc.setRemoteDescription(desc).then(function() {
        if (rec.closed || !S.peers.has(handle)) return;
        var pending = rec.pendingCandidates || [];
        rec.pendingCandidates = [];
        var p = Promise.resolve();
        pending.forEach(function(cand) {
          p = p.then(function() {
            if (rec.closed || !S.peers.has(handle)) return;
            return rec.pc.addIceCandidate(cand).catch(function(err) {
              if (!S.peers.has(handle)) return;
              var msg = 'addIceCandidate failed: ' + (err && err.message ? err.message : String(err));
              S.pushEvent(6, handle, 0, new TextEncoder().encode(msg));
            });
          });
        });
        return p;
      });
    }).catch(function(err) {
      if (!S.peers.has(handle)) return;
      var msg = 'setRemoteDescription failed: ' + (err && err.message ? err.message : String(err));
      S.pushEvent(6, handle, 0, new TextEncoder().encode(msg));
    });
    return 1;
  },

  freeserf_webrtc_add_ice_candidate__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_add_ice_candidate: function(handle, jsonPtr) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || S.dead || !S.peers.has(handle)) return 0;
    var rec = S.peers.get(handle);
    if (!rec || rec.closed) return 0;
    var json = UTF8ToString(jsonPtr);
    var cand = null;
    try {
      var obj = JSON.parse(json);
      cand = new RTCIceCandidate(obj);
    } catch (e) {
      S.pushEvent(6, handle, 0,
        new TextEncoder().encode('invalid ICE candidate'));
      return 0;
    }
    if (!rec.pc.remoteDescription || !rec.pc.remoteDescription.type) {
      rec.pendingCandidates.push(cand);
      return 1;
    }
    rec.chain = rec.chain.then(function() {
      if (rec.closed || !S.peers.has(handle)) return;
      return rec.pc.addIceCandidate(cand).catch(function(err) {
        if (!S.peers.has(handle)) return;
        var msg = 'addIceCandidate failed: ' + (err && err.message ? err.message : String(err));
        S.pushEvent(6, handle, 0, new TextEncoder().encode(msg));
      });
    }).catch(function(err) {
      if (!S.peers.has(handle)) return;
      var msg = 'addIceCandidate chain failed: ' + (err && err.message ? err.message : String(err));
      S.pushEvent(6, handle, 0, new TextEncoder().encode(msg));
    });
    return 1;
  },

  freeserf_webrtc_send__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_send: function(handle, dataPtr, len) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || S.dead || !S.peers.has(handle)) return 0;
    var rec = S.peers.get(handle);
    if (!rec || rec.closed || !rec.dc) return 0;
    if (rec.dc.readyState !== 'open') return 0;
    if (len < 0 || dataPtr === 0) return 0;
    try {
      var copy = new Uint8Array(len);
      copy.set(HEAPU8.subarray(dataPtr, dataPtr + len));
      rec.dc.send(copy);
      return 1;
    } catch (e) {
      return 0;
    }
  },

  freeserf_webrtc_buffered_amount__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_buffered_amount: function(handle) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || !S.peers.has(handle)) return 0;
    var rec = S.peers.get(handle);
    if (!rec || !rec.dc) return 0;
    try {
      return rec.dc.bufferedAmount || 0;
    } catch (e) {
      return 0;
    }
  },

  freeserf_webrtc_close_peer__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_close_peer: function(handle) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || !S.peers.has(handle)) return;
    var rec = S.peers.get(handle);
    S.peers.delete(handle);
    if (!rec) return;
    rec.closed = true;
    try { if (rec.dc) rec.dc.close(); } catch (e) {}
    try { if (rec.pc) rec.pc.close(); } catch (e) {}
  },

  freeserf_webrtc_pop_event__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_pop_event: function(outTypePtr, outHandlePtr, outCodePtr, outLenPtr) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || S.current || S.events.length === 0) return 0;
    var ev = S.events.shift();
    S.totalBytes -= (ev.data ? ev.data.length : 0);
    S.current = ev;
    HEAP32[outTypePtr >> 2] = ev.type | 0;
    HEAP32[outHandlePtr >> 2] = ev.handle | 0;
    HEAP32[outCodePtr >> 2] = ev.code | 0;
    HEAP32[outLenPtr >> 2] = ev.data ? ev.data.length : 0;
    return 1;
  },

  freeserf_webrtc_read_event_data__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_read_event_data: function(dstPtr, cap) {
    var S = globalThis.__freeserfWebrtc;
    if (!S || !S.current) return -1;
    var ev = S.current;
    var data = ev.data;
    var len = data ? data.length : 0;
    /* cap==0 or dstPtr==0 acts as discard/consume. */
    if (cap === 0 || dstPtr === 0) {
      S.current = null;
      return len;
    }
    if (cap < len) {
      return -1;
    }
    if (len > 0) {
      HEAPU8.set(data, dstPtr);
    }
    S.current = null;
    return len;
  },

  freeserf_webrtc_config_timeout_ms__deps: ['$FREESERF_WEBRTC'],
  freeserf_webrtc_config_timeout_ms: function() {
    try {
      var v = globalThis.FREESERF_MP_SNAPSHOT_TIMEOUT_MS;
      if (typeof v !== 'number' || !isFinite(v)) return 0;
      v = Math.floor(v);
      if (v < 1 || v > 600000) return 0;
      return v;
    } catch (e) {
      return 0;
    }
  }
});
