use std::io;
use std::sync::mpsc::{self, SyncSender, TrySendError};
use std::sync::Arc;
use std::thread;

const REUSABLE_WORKERS: usize = 4;

pub(crate) struct Workers<Job, Serve> {
    idle_senders: Vec<SyncSender<Job>>,
    serve: Arc<Serve>,
}

impl<Job, Serve> Workers<Job, Serve>
where
    Job: Send + 'static,
    Serve: Fn(Job) + Send + Sync + 'static,
{
    pub(crate) fn new(serve: Serve) -> Self {
        let serve = Arc::new(serve);
        let mut idle_senders = Vec::with_capacity(REUSABLE_WORKERS);
        for _ in 0..REUSABLE_WORKERS {
            // Rendezvous only. A stalled I/O request never queues another connection behind it.
            let (sender, receiver) = mpsc::sync_channel(0);
            let serve_job = Arc::clone(&serve);
            match thread::Builder::new().spawn(move || {
                while let Ok(job) = receiver.recv() {
                    serve_job(job);
                }
            }) {
                Ok(_) => idle_senders.push(sender),
                Err(err) => {
                    eprintln!("[rbc-bridge-daemon] cannot start reusable worker: {err}");
                    break;
                }
            }
        }
        Self { idle_senders, serve }
    }

    pub(crate) fn dispatch(&self, mut job: Job) -> io::Result<()> {
        for sender in &self.idle_senders {
            match sender.try_send(job) {
                Ok(()) => return Ok(()),
                Err(TrySendError::Full(returned) | TrySendError::Disconnected(returned)) => {
                    job = returned;
                }
            }
        }
        // The listener already holds one of its bounded connection slots for this job.
        let serve_job = Arc::clone(&self.serve);
        thread::Builder::new().spawn(move || serve_job(job))?;
        Ok(())
    }
}
