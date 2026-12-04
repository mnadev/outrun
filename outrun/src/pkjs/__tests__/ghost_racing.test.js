/**
 * ghost_racing.test.js - Tests for Ghost Racing module
 */

describe('GhostRacing', () => {
  let GhostRacing;

  beforeEach(() => {
    // Clear all storage to ensure isolation
    localStorage.clear();
    jest.resetModules();
    GhostRacing = require('../ghost_racing');
  });

  describe('saveGhost', () => {
    it('returns null with insufficient points', () => {
      const result = GhostRacing.saveGhost('Test', [
        { lat: 40.7, lng: -73.9, timestamp: 0 },
        { lat: 40.71, lng: -73.9, timestamp: 1000 }
      ], 60, 100);
      expect(result).toBeNull();
    });

    it('saves ghost with valid data', () => {
      const points = [];
      for (let i = 0; i < 10; i++) {
        points.push({ lat: 40.7 + i * 0.001, lng: -73.9, timestamp: i * 5000 });
      }
      const result = GhostRacing.saveGhost('My Run', points, 300, 1000);

      expect(result).not.toBeNull();
      expect(result.name).toBe('My Run');
      expect(result.id).toContain('ghost_');
    });
  });

  describe('loadGhosts', () => {
    it('returns empty array when no ghosts saved', () => {
      const ghosts = GhostRacing.loadGhosts();
      expect(Array.isArray(ghosts)).toBe(true);
    });
  });

  describe('robustness', () => {
    it('names a saved run without locale support (some JS runtimes lack it)', () => {
      const realLocale = Date.prototype.toLocaleDateString;
      Date.prototype.toLocaleDateString = () => { throw new Error('no Intl'); };
      try {
        const points = [];
        for (let i = 0; i < 10; i++) {
          points.push({ lat: 40.7 + i * 0.001, lng: -73.9, timestamp: i * 5000 });
        }
        const ghost = GhostRacing.saveGhost(null, points, 45000, 1000);
        expect(ghost).not.toBeNull();
        expect(ghost.name).toMatch(/^Run \d{4}-\d{2}-\d{2}$/);
      } finally {
        Date.prototype.toLocaleDateString = realLocale;
      }
    });

    it('treats corrupted storage as no ghosts instead of throwing', () => {
      localStorage.setItem('outrun_ghost_runs', '{not json');
      expect(GhostRacing.loadGhosts()).toEqual([]);
    });
  });

  describe('storage', () => {
    // A fix a second for n seconds.
    function oneHertz(n) {
      const points = [];
      for (let i = 0; i < n; i++) {
        points.push({ lat: 40.7 + i * 0.00003, lng: -73.9, timestamp: 1000000 + i * 1000 });
      }
      return points;
    }

    it('keeps only the newest 3 runs', () => {
      for (let i = 0; i < 4; i++) {
        GhostRacing.saveGhost('Run ' + i, oneHertz(20), 20000, 60);
      }
      expect(GhostRacing.loadGhosts().map((g) => g.name)).toEqual(['Run 3', 'Run 2', 'Run 1']);
    });

    it('thins a saved run to a point every 5 s, keeping both ends', () => {
      const ghost = GhostRacing.saveGhost('Thin', oneHertz(61), 60000, 180);
      expect(ghost.points.length).toBe(13); // 0, 5, ..., 60 s
      expect(ghost.points[0].timestamp).toBe(0);
      expect(ghost.points[12].timestamp).toBe(60000);
    });

    it('an old 20-run store loads as its newest 3', () => {
      const old = [];
      for (let i = 0; i < 20; i++) {
        old.push({ id: 'g' + i, name: 'R' + i, points: [], totalTime: 1, totalDistance: 1 });
      }
      localStorage.setItem('outrun_ghost_runs', JSON.stringify(old));
      expect(GhostRacing.loadGhosts().map((g) => g.id)).toEqual(['g0', 'g1', 'g2']);
    });

    it('full storage drops the oldest run and still keeps the new one', () => {
      GhostRacing.saveGhost('A', oneHertz(20), 20000, 60);
      GhostRacing.saveGhost('B', oneHertz(20), 20000, 60);
      const realSet = localStorage.setItem;
      let refused = 0;
      localStorage.setItem = function (key, value) {
        if (JSON.parse(value).length > 2) {
          refused++;
          throw new Error('QuotaExceededError');
        }
        realSet.call(this, key, value);
      };
      try {
        expect(GhostRacing.saveGhost('C', oneHertz(20), 20000, 60)).not.toBeNull();
      } finally {
        localStorage.setItem = realSet;
      }
      expect(refused).toBe(1);
      expect(GhostRacing.loadGhosts().map((g) => g.name)).toEqual(['C', 'B']);
    });

    it('storage that always refuses never breaks saving', () => {
      const realSet = localStorage.setItem;
      localStorage.setItem = function () { throw new Error('denied'); };
      try {
        expect(GhostRacing.saveGhost('X', oneHertz(20), 20000, 60)).not.toBeNull();
      } finally {
        localStorage.setItem = realSet;
      }
    });
  });

  describe('pausing', () => {
    function straightGhost() {
      // 1 km in 300 s, a point every 10 s.
      const points = [];
      for (let i = 0; i <= 30; i++) {
        points.push({ lat: 40.7 + (i * 33.3) / 111000, lng: -73.9, timestamp: i * 10000 });
      }
      return GhostRacing.saveGhost('Last run', points, 300 * 1000, 1000);
    }

    it('freezes the ghost while you are paused', () => {
      const ghost = straightGhost();
      const realNow = Date.now;
      let now = 5000000;
      Date.now = () => now;
      try {
        GhostRacing.startRacing(ghost.id);
        now += 60000; // 60 s of running, matching the ghost's pace (200 m)
        GhostRacing.pause();
        now += 120000; // a two-minute stop
        GhostRacing.resume();
        const pos = GhostRacing.getGhostPosition(0, 0, 200);
        expect(Math.abs(pos.distanceDiff)).toBeLessThan(40);
      } finally {
        Date.now = realNow;
      }
    });

    it('auto-pauses after 5 still reports, resumes on moving', () => {
      const ghost = straightGhost();
      GhostRacing.startRacing(ghost.id);
      expect(GhostRacing.isAutoPaused()).toBe(false);
      for (let i = 0; i < 4; i++) GhostRacing.noteMoving(false);
      expect(GhostRacing.isAutoPaused()).toBe(false); // not yet (4 < 5)
      GhostRacing.noteMoving(false);
      expect(GhostRacing.isAutoPaused()).toBe(true);
      GhostRacing.noteMoving(false); // extra stills stay paused, not double
      expect(GhostRacing.isAutoPaused()).toBe(true);
      GhostRacing.noteMoving(true); // moving again: the ghost resumes
      expect(GhostRacing.isAutoPaused()).toBe(false);
    });

    it('a manual pause stays in charge over stills and moving', () => {
      const ghost = straightGhost();
      GhostRacing.startRacing(ghost.id);
      GhostRacing.pause(); // the watch's PAUSE command
      for (let i = 0; i < 6; i++) GhostRacing.noteMoving(false);
      // Stills must not convert the manual pause into an auto one...
      expect(GhostRacing.isAutoPaused()).toBe(false);
      GhostRacing.noteMoving(true);
      // ...and a moving report must not resume it either.
      expect(GhostRacing.isAutoPaused()).toBe(false);
      GhostRacing.resume(); // only the runner resumes it
      // After the manual resume the still counter starts fresh.
      for (let i = 0; i < 5; i++) GhostRacing.noteMoving(false);
      expect(GhostRacing.isAutoPaused()).toBe(true);
    });

    it('noteMoving without a race is a no-op', () => {
      expect(() => GhostRacing.noteMoving(false)).not.toThrow();
      expect(GhostRacing.isAutoPaused()).toBe(false);
    });
  });

  describe('gapLabel', () => {
    it('shows meters ahead or behind, short enough for the watch', () => {
      expect(GhostRacing.gapLabel({ distanceDiff: 12 })).toBe('ghost +12m');
      expect(GhostRacing.gapLabel({ distanceDiff: -40 })).toBe('ghost -40m');
      expect(GhostRacing.gapLabel({ distanceDiff: 0 })).toBe('ghost even');
      expect(GhostRacing.gapLabel({ ghostFinished: true })).toBe('ghost done');
    });
  });

  describe('deleteGhost', () => {
    it('deletes a ghost without error', () => {
      const points = [];
      for (let i = 0; i < 10; i++) {
        points.push({ lat: 40.7 + i * 0.001, lng: -73.9, timestamp: i * 5000 });
      }

      const ghost = GhostRacing.saveGhost('Test', points, 300, 1000);

      // Should not throw
      expect(() => GhostRacing.deleteGhost(ghost.id)).not.toThrow();
    });
  });

  describe('startRacing', () => {
    it('returns false for non-existent ghost', () => {
      expect(GhostRacing.startRacing('fake-id')).toBe(false);
    });

    it('returns true with valid ghost', () => {
      const points = [];
      for (let i = 0; i < 10; i++) {
        points.push({ lat: 40.7 + i * 0.001, lng: -73.9, timestamp: i * 5000 });
      }
      const ghost = GhostRacing.saveGhost('Test', points, 300, 1000);

      expect(GhostRacing.startRacing(ghost.id)).toBe(true);
    });
  });

  describe('isRacing', () => {
    it('returns false initially', () => {
      expect(GhostRacing.isRacing()).toBe(false);
    });
  });

  describe('createMockGhosts', () => {
    it('creates demo ghosts array', () => {
      const ghosts = GhostRacing.createMockGhosts();
      expect(Array.isArray(ghosts)).toBe(true);
      expect(ghosts.length).toBeGreaterThan(0);
    });

    it('stores totalTime in milliseconds', () => {
      const ghosts = GhostRacing.createMockGhosts();
      // 5K in 25min -> 1500s -> 1,500,000ms. Regression: this used to be 1500
      // (seconds), which broke speed/finish math in getGhostPosition.
      expect(ghosts[0].totalTime).toBe(1500 * 1000);
    });
  });

  describe('getGhostPosition', () => {
    let Racing;
    const baseTime = 1000000;

    // Straight-line ghost so cumulative distance is predictable.
    function buildLinearGhost(numPoints, metersPerStep, msPerStep) {
      const points = [];
      const startLat = 40.7829;
      for (let i = 0; i < numPoints; i++) {
        // ~10m per 0.00009 deg latitude near NYC.
        const latStep = (metersPerStep / 10) * 0.00009;
        points.push({
          lat: startLat + i * latStep,
          lng: -73.9654,
          timestamp: i * msPerStep
        });
      }
      return {
        id: 'ghost_test',
        name: 'Test Ghost',
        date: baseTime,
        points: points,
        totalTime: msPerStep * (numPoints - 1),
        totalDistance: metersPerStep * (numPoints - 1)
      };
    }

    beforeEach(() => {
      localStorage.clear();
      jest.resetModules();
      Racing = require('../ghost_racing');
      jest.useFakeTimers();
      jest.setSystemTime(baseTime);
    });

    afterEach(() => {
      jest.useRealTimers();
    });

    it('returns null when not racing', () => {
      expect(Racing.getGhostPosition(40.7829, -73.9654, 0)).toBeNull();
    });

    it('reports ahead when the runner has covered more ground than the ghost', () => {
      const ghost = buildLinearGhost(11, 10, 1000); // 100m over 10s
      localStorage.setItem('outrun_ghost_runs', JSON.stringify([ghost]));
      Racing.startRacing(ghost.id);

      // 5s in: the ghost is ~50m along; the runner is at 70m -> ahead.
      jest.setSystemTime(baseTime + 5000);
      const pos = Racing.getGhostPosition(40.7829, -73.9654, 70);

      expect(pos).not.toBeNull();
      expect(pos.ghostFinished).toBe(false);
      expect(pos.distanceDiff).toBeGreaterThan(0);
      expect(pos.timeDiff).toBeGreaterThan(0);
    });

    it('reports behind when the runner has covered less ground than the ghost', () => {
      const ghost = buildLinearGhost(11, 10, 1000);
      localStorage.setItem('outrun_ghost_runs', JSON.stringify([ghost]));
      Racing.startRacing(ghost.id);

      jest.setSystemTime(baseTime + 5000);
      const pos = Racing.getGhostPosition(40.7829, -73.9654, 30);

      expect(pos).not.toBeNull();
      expect(pos.ghostFinished).toBe(false);
      expect(pos.distanceDiff).toBeLessThan(0);
      expect(pos.timeDiff).toBeLessThan(0);
    });

    it('reports finished once elapsed exceeds the ghost total time', () => {
      const ghost = buildLinearGhost(6, 10, 1000); // 50m over 5s = 5000ms
      localStorage.setItem('outrun_ghost_runs', JSON.stringify([ghost]));
      Racing.startRacing(ghost.id);

      // Past the ghost's total time -> the previously-unreachable finished
      // branch must now fire.
      jest.setSystemTime(baseTime + 6000);
      const pos = Racing.getGhostPosition(40.7829, -73.9654, 999);

      expect(pos).not.toBeNull();
      expect(pos.ghostFinished).toBe(true);
    });
  });
});
