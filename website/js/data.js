/* Sample data (fictional), the same as the C++ version.
 * Zone: [name, shade places (0 = not a rest point), x, y on the map] */
"use strict";
const ZONES = [
  ["Site Gate", 0, 3, 5], ["Rest Cabin", 6, 1.4, 5.4], ["Tower A Ground", 0, 3, 3.8], ["Tower A Level 5", 0, 1.5, 3.2],
  ["Tower A Roof", 0, 0, 2.6], ["Tower B Ground", 0, 6.2, 2.9], ["Tower B Level 3", 0, 7.9, 3.6], ["Car Park Slab", 0, 4.3, 2.7],
  ["Rebar Yard", 0, 4.3, 1.3], ["Shade Tent 1", 4, 4.7, 4.3], ["Crane Base", 0, 3, 0.3], ["Excavation Pit", 0, 1.4, -0.4],
  ["Material Store", 0, 5.2, 5.4], ["Shade Tent 2", 4, 7.9, 2.2], ["Landscaping", 0, -0.3, 0.4]];
/* Walking paths between zones (undirected edges) */
const PATHS = [[0, 1], [0, 2], [0, 12], [2, 3], [3, 4], [2, 9], [2, 7], [9, 7], [7, 5], [5, 6], [5, 13], [7, 8], [8, 10], [10, 11], [11, 14], [12, 8]];
/* Workers at 10:00: [id, name, crew, zone, minutes in sun today, minutes since rest, breaks] */
const SEED = [
  [5050, "Ravi Kumar", "A", 4, 150, 45, 2], [5012, "Mohammed Aslam", "A", 4, 135, 30, 3], [5071, "Suresh Pillai", "A", 4, 120, 15, 3],
  [5033, "Imran Khan", "A", 4, 105, 0, 4], [5094, "Arjun Das", "B", 11, 150, 60, 2], [5026, "Bilal Ahmed", "B", 11, 120, 15, 3],
  [5081, "Rajesh Nair", "B", 11, 90, 0, 4], [5018, "Tariq Hussain", "B", 10, 135, 30, 2], [5062, "Manoj Singh", "B", 10, 105, 15, 3],
  [5045, "Abdul Rahman", "C", 8, 120, 45, 2], [5099, "Deepak Yadav", "C", 8, 90, 15, 4], [5007, "Faisal Iqbal", "C", 8, 75, 0, 5],
  [5058, "Sanjay Patil", "C", 6, 135, 30, 2], [5039, "Nadeem Akhtar", "C", 6, 105, 15, 3], [5077, "Prakash Rao", "C", 6, 90, 0, 4],
  [5021, "Hamid Ali", "D", 7, 120, 15, 3], [5066, "Vinod Kumar", "D", 7, 105, 0, 4], [5003, "Shahid Mehmood", "D", 7, 150, 15, 2],
  [5085, "Anil Thomas", "D", 3, 135, 15, 2], [5042, "Kamal Hossain", "D", 3, 120, 0, 3], [5029, "Ramesh Babu", "A", 3, 90, 30, 4],
  [5091, "Javed Iqbal", "B", 14, 165, 75, 1], [5015, "Gopal Shetty", "C", 14, 120, 15, 3], [5068, "Rashid Mia", "D", 12, 60, 0, 5]];
/* Rules */
const ROUND_MIN = 15, ROTA_SLOTS = 4, MAX_WALK = 2;
const limitFor = t => t >= 40 ? 30 : t >= 35 ? 45 : 60;          // example site policy (minutes in sun)
const bandFor = t => t >= 40 ? "Extreme heat" : t >= 35 ? "High heat" : "Moderate heat";
