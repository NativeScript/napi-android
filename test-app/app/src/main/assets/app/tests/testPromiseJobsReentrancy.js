// Promise jobs (async/await continuations) must run only when no JS is on the stack, like a browser's
// microtask checkpoint. A native call made from inside a job that calls back into JS (here
// JS -> Java Runnable.run() -> JS) must not drain the queue again, or an unrelated continuation runs
// in the middle of that job. UI frameworks hit this when a flush (itself a job) removes a native view
// whose Java listener calls back into JS: the continuation then wrote state in the middle of the flush.
describe('promise jobs and native -> JS callbacks', () => {
    function callJsThroughJava(onRun) {
        // Runnable is implemented in JS; run() goes JS -> Java proxy -> JS callback (a nested host scope).
        new java.lang.Runnable({ run: onRun }).run();
    }

    it('does not run a continuation inside a JS callback made from a job', (done) => {
        const order = [];
        async function work() {
            await null;
            order.push('continuation');
        }
        Promise.resolve().then(() => {
            order.push('job:start');
            work();
            callJsThroughJava(() => order.push('java callback'));
            order.push('job:end');
        });
        setTimeout(() => {
            expect(order).toEqual(['job:start', 'java callback', 'job:end', 'continuation']);
            done();
        }, 10);
    });

    it('runs jobs queued by a nested callback after the current job', (done) => {
        const order = [];
        Promise.resolve().then(() => {
            order.push('a');
            callJsThroughJava(() => Promise.resolve().then(() => order.push('queued by callback')));
            order.push('b');
        });
        setTimeout(() => {
            expect(order).toEqual(['a', 'b', 'queued by callback']);
            done();
        }, 10);
    });

    it('does not run a continuation inside a JS callback made from a timer callback', (done) => {
        const order = [];
        setTimeout(() => {
            order.push('timer:start');
            (async () => {
                await null;
                order.push('continuation');
            })();
            callJsThroughJava(() => order.push('java callback'));
            order.push('timer:end');
        }, 0);
        setTimeout(() => {
            expect(order).toEqual(['timer:start', 'java callback', 'timer:end', 'continuation']);
            done();
        }, 20);
    });
});
